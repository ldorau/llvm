#!/usr/bin/env bash
# GSD-12043: exercise every selected GPU in each hierarchy/adapter/Sysman mode.
set -uo pipefail

SRC_DIR=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)
read -r -a HIERARCHY_LIST <<<"${HIERARCHIES:-FLAT COMPOSITE}"
read -r -a ADAPTER_LIST <<<"${ADAPTERS:-1 2}"
read -r -a SYSMAN_LIST <<<"${SYSMAN_MODES:-legacy standalone}"
read -r -a PROGRAM_LIST <<<"${PROGRAMS:-orig repro}"
HOST_CXX=${HOST_CXX:-g++}
CXX=${CXX:-$(command -v icpx || command -v clang++ || true)}
TOLERANCE_MIB=${TOLERANCE_MIB:-128}
TIMEOUT_SECONDS=${TIMEOUT_SECONDS:-180}
DISCOVERY_ONLY=${DISCOVERY_ONLY:-0}

die() { echo "ERROR: $*" >&2; exit 2; }
[[ $# == 0 ]] || die "this script takes environment variables, not arguments"
[[ -z ${ZE_AFFINITY_MASK:-} ]] ||
	die "unset ZE_AFFINITY_MASK to expose both tiles; use GPU_INDICES for allocation targets"
[[ $TOLERANCE_MIB =~ ^[0-9]+$ ]] || die "TOLERANCE_MIB must be an integer"
[[ $TIMEOUT_SECONDS =~ ^[1-9][0-9]*$ ]] || die "TIMEOUT_SECONDS must be positive"
[[ $DISCOVERY_ONLY == 0 || $DISCOVERY_ONLY == 1 ]] || die "DISCOVERY_ONLY must be 0 or 1"
[[ -z ${ALLOCATION_MIB:-} || $ALLOCATION_MIB =~ ^[1-9][0-9]*$ ]] ||
	die "ALLOCATION_MIB must be positive"
for h in "${HIERARCHY_LIST[@]}"; do
	[[ $h == FLAT || $h == COMPOSITE ]] || die "unknown hierarchy: $h"
done
for a in "${ADAPTER_LIST[@]}"; do
	[[ $a == 1 || $a == 2 ]] || die "unknown adapter: $a"
done
for m in "${SYSMAN_LIST[@]}"; do
	[[ $m == legacy || $m == standalone ]] || die "unknown Sysman mode: $m"
done
for p in "${PROGRAM_LIST[@]}"; do
	[[ $p == orig || $p == repro ]] || die "unknown program: $p"
done
((${#HIERARCHY_LIST[@]} && ${#ADAPTER_LIST[@]} &&
	${#SYSMAN_LIST[@]} && ${#PROGRAM_LIST[@]})) || die "empty test matrix"
[[ -n $CXX ]] || die "set CXX to a SYCL compiler"
command -v timeout >/dev/null || die "GNU timeout is required"
ulimit -c 0

[[ $CXX == /* || $CXX != */* ]] || CXX="$PWD/$CXX"
[[ $HOST_CXX == /* || $HOST_CXX != */* ]] || HOST_CXX="$PWD/$HOST_CXX"
[[ -z ${L0_INCLUDE:-} || $L0_INCLUDE == /* ]] || L0_INCLUDE="$PWD/$L0_INCLUDE"
[[ -z ${L0_LIBDIR:-} || $L0_LIBDIR == /* ]] || L0_LIBDIR="$PWD/$L0_LIBDIR"

BUILD_DIR=$(mktemp -d) || die "mktemp failed"
cleanup() {
	rm -f -- "$BUILD_DIR/orig.x" "$BUILD_DIR/repro.x" "$BUILD_DIR/l0_probe" \
		"$BUILD_DIR/igdrcl_dumped.config"
	rmdir -- "$BUILD_DIR" || echo "Retained additional diagnostic files in $BUILD_DIR" >&2
}
trap cleanup EXIT
cd -- "$BUILD_DIR" || die "cannot enter $BUILD_DIR"

RESULTS=()
FAILED=0
INCOMPLETE=0
record() {
	local status=$6
	RESULTS+=("$(printf '%-9s %-10s %-7s %-11s %-5s %s' "$@")")
	case $status in
		PASS | LIST | PROBE) ;;
		UNSUPPORTED | SKIP) INCOMPLETE=1 ;;
		*) FAILED=1 ;;
	esac
}

# The programs emit a final status line and a matching exit code. Never infer
# support, allocation failure, or device count from an abort message.
capture() {
	local success=$1
	shift
	if OUT=$(timeout --kill-after=10s "$TIMEOUT_SECONDS" "$@" 2>&1); then
		RC=0
	else
		RC=$?
	fi
	printf '%s\n' "$OUT"
	STATUS=$(sed -n 's/^RESULT \([A-Z]*\)\( .*\)\?$/\1/p' <<<"$OUT")
	case "$RC:$STATUS" in
		"0:$success" | 77:UNSUPPORTED) ;;
		78:SKIP) [[ $success == PASS ]] || STATUS=ERROR ;;
		1:FAIL) [[ $success == PASS ]] || STATUS=ERROR ;;
		*) STATUS=ERROR ;;
	esac
	if [[ $STATUS == ERROR ]]; then
		echo "Runner error: exit=$RC (124 indicates timeout)"
	fi
}

echo "=== Compiler"
"$CXX" --version || die "cannot run $CXX"
echo "=== Building in $BUILD_DIR"
L0_FLAGS=()
[[ -z ${L0_INCLUDE:-} ]] || L0_FLAGS+=(-I"$L0_INCLUDE")
[[ -z ${L0_LIBDIR:-} ]] || L0_FLAGS+=(-L"$L0_LIBDIR" "-Wl,-rpath,$L0_LIBDIR")
if ! "$HOST_CXX" -std=c++17 "${L0_FLAGS[@]}" "$SRC_DIR/l0_probe.cpp" \
	-o "$BUILD_DIR/l0_probe" -lze_loader; then
	echo "ERROR: failed to build l0_probe (check L0_INCLUDE and L0_LIBDIR)" >&2
	exit 1
fi
BUILT_PROGRAMS=()
for p in "${PROGRAM_LIST[@]}"; do
	if "$CXX" -std=c++17 -fsycl -g -O0 "$SRC_DIR/$p.cpp" -o "$BUILD_DIR/$p.x"; then
		BUILT_PROGRAMS+=("$p")
	else
		record "$p" "-" "-" "-" "-" BUILD_ERROR
	fi
done

for h in "${HIERARCHY_LIST[@]}"; do
	for m in "${SYSMAN_LIST[@]}"; do
		if [[ $m == legacy ]]; then
			sysman_env=1; zesinit=0
		else
			sysman_env=0; zesinit=1
		fi
		MODE_ENV=(env "ZE_FLAT_DEVICE_HIERARCHY=$h" "ZES_ENABLE_SYSMAN=$sysman_env"
			"UR_L0_ENABLE_SYSMAN_ENV_DEFAULT=$sysman_env"
			"UR_L0_ENABLE_ZESINIT_DEFAULT=$zesinit")
		echo "=== Native probe: $h $m"
		capture PROBE "${MODE_ENV[@]}" "$BUILD_DIR/l0_probe" "$m"
		record l0_probe "$h" "-" "$m" "-" "$STATUS"

		for a in "${ADAPTER_LIST[@]}"; do
			v2=$((a - 1))
			RUN_ENV=("${MODE_ENV[@]}" "ONEAPI_DEVICE_SELECTOR=level_zero:gpu"
				"SYCL_UR_USE_LEVEL_ZERO_V2=$v2" "UR_LOADER_USE_LEVEL_ZERO_V2=$v2")
			for p in "${BUILT_PROGRAMS[@]}"; do
				echo "=== Discover: $p $h v$a $m"
				capture LIST "${RUN_ENV[@]}" "$BUILD_DIR/$p.x" --list
				if [[ $STATUS != LIST ]]; then
					record "$p" "$h" "v$a" "$m" "-" "$STATUS"
					continue
				fi
				count=$(sed -n 's/^DEVICE_COUNT \([0-9]*\)$/\1/p' <<<"$OUT")
				if [[ ! $count =~ ^[1-9][0-9]*$ ]]; then
					record "$p" "$h" "v$a" "$m" "-" BAD_DEVICE_COUNT
					continue
				fi
				if [[ $DISCOVERY_ONLY == 1 ]]; then
					record "$p" "$h" "v$a" "$m" "-" LIST
					continue
				fi
				GPUS=()
				if [[ -n ${GPU_INDICES:-} ]]; then
					read -r -a GPUS <<<"$GPU_INDICES"
				else
					for ((gpu = 0; gpu < count; gpu++)); do GPUS+=("$gpu"); done
				fi
				((${#GPUS[@]})) || die "GPU_INDICES is empty"
				[[ $p == orig ]] && allocation=61440 || allocation=16384
				allocation=${ALLOCATION_MIB:-$allocation}
				for gpu in "${GPUS[@]}"; do
					echo "=== Allocate: $p $h v$a $m GPU=$gpu"
					capture PASS "${RUN_ENV[@]}" "$BUILD_DIR/$p.x" \
						"$gpu" "$allocation" "$TOLERANCE_MIB"
					record "$p" "$h" "v$a" "$m" "$gpu" "$STATUS"
				done
			done
		done
	done
done

echo "=== Summary"
printf '%-9s %-10s %-7s %-11s %-5s %s\n' PROGRAM HIERARCHY ADAPTER SYSMAN GPU RESULT
printf '%s\n' "${RESULTS[@]}"
((FAILED == 0)) || exit 1
((INCOMPLETE == 0)) || exit 77
exit 0
