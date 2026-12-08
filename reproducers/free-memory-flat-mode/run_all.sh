#!/bin/bash
#
# Builds and runs all reproducers of the wrong free memory reported for the
# tiles of a multi-tile GPU in FLAT hierarchy mode, and prints a summary.
#
# Environment:
#   CXX         SYCL compiler (default: icpx if available, otherwise clang++)
#   HOST_CXX    compiler for the Level Zero probe (default: g++)
#   L0_INCLUDE  directory containing level_zero/ze_api.h, if not in the
#               default include path
#   HIERARCHIES hierarchy modes to test (default: "FLAT COMPOSITE")
#   ADAPTERS    Level Zero adapter versions to test (default: "1 2")
#
# bug_test.bats is not run, since it needs the reporter's test harness.
#
# Exit status: 0 if no reproducer failed, 1 otherwise.

set -u

SRC_DIR=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
HIERARCHIES=${HIERARCHIES:-"FLAT COMPOSITE"}
ADAPTERS=${ADAPTERS:-"1 2"}
HOST_CXX=${HOST_CXX:-g++}
if [ -z "${CXX:-}" ]; then
	if command -v icpx >/dev/null; then CXX=icpx; else CXX=clang++; fi
fi

BUILD_DIR=$(mktemp -d)
trap 'rm -rf "$BUILD_DIR"' EXIT

RESULTS=()
FAILED=0

add_result() {
	RESULTS+=("$(printf '%-10s %-10s %-8s %-4s %-12s %s' "$@")")
}

echo "=== Building in $BUILD_DIR"
L0_FLAGS=()
[ -n "${L0_INCLUDE:-}" ] && L0_FLAGS=(-I"$L0_INCLUDE")
if ! "$HOST_CXX" "${L0_FLAGS[@]}" "$SRC_DIR/l0_probe.cpp" -o "$BUILD_DIR/l0_probe" -lze_loader; then
	echo "Failed to build l0_probe.cpp (set L0_INCLUDE?)"
	exit 1
fi
PROGRAMS=()
for p in orig repro; do
	if "$CXX" -fsycl -g -O0 "$SRC_DIR/$p.cpp" -o "$BUILD_DIR/$p.x"; then
		PROGRAMS+=("$p")
	else
		echo "Failed to build $p.cpp with $CXX"
		add_result "$p" "-" "-" "-" "BUILD_ERROR" ""
		FAILED=1
	fi
done

for h in $HIERARCHIES; do
	echo
	echo "=== Level Zero probe, ZE_FLAT_DEVICE_HIERARCHY=$h"
	ZE_FLAT_DEVICE_HIERARCHY=$h "$BUILD_DIR/l0_probe" 2>&1
done

# Classifies one run of a SYCL reproducer from its exit code and output.
classify() {
	local rc=$1 out=$2
	if [ "$rc" -eq 0 ]; then
		echo PASS
	elif grep -q 'ptr = (nil)' <<<"$out"; then
		echo SKIP
	elif grep -q 'terminate called' <<<"$out"; then
		echo EXCEPTION
	elif grep -q 'Assertion' <<<"$out"; then
		echo FAIL
	else
		echo "ERROR($rc)"
	fi
}

for p in "${PROGRAMS[@]}"; do
	for h in $HIERARCHIES; do
		for a in $ADAPTERS; do
			[ "$a" = 2 ] && v2=1 || v2=0
			run() {
				ONEAPI_DEVICE_SELECTOR=level_zero:gpu ZE_FLAT_DEVICE_HIERARCHY=$h \
					SYCL_UR_USE_LEVEL_ZERO_V2=$v2 "$BUILD_DIR/$p.x" "$1" 2>&1
			}
			out=$(run 0)
			rc=$?
			count=$(sed -n 's/^There are \([0-9]*\) levelzero GPUs$/\1/p' <<<"$out")
			if [ -z "$count" ] || [ "$count" -eq 0 ]; then
				echo "$out"
				add_result "$p" "$h" "v$a" "-" "NO_DEVICES" ""
				FAILED=1
				continue
			fi
			for ((gpu = 0; gpu < count; gpu++)); do
				[ "$gpu" -gt 0 ] && { out=$(run "$gpu"); rc=$?; }
				echo
				echo "=== $p.x $gpu, ZE_FLAT_DEVICE_HIERARCHY=$h, Level Zero v$a"
				echo "$out"
				result=$(classify "$rc" "$out")
				case $result in
				PASS | SKIP) ;;
				*) FAILED=1 ;;
				esac
				case $result in
				SKIP) detail="allocation failed, GPU too small" ;;
				EXCEPTION) detail=$(grep -m1 'what()' <<<"$out" | sed 's/^ *//') ;;
				*) detail=$(grep -o 'Should be 0): [0-9-]*' <<<"$out" | head -1) ;;
				esac
				add_result "$p" "$h" "v$a" "$gpu" "$result" "$detail"
			done
		done
	done
done

echo
echo "=== Summary"
printf '%-10s %-10s %-8s %-4s %-12s %s\n' PROGRAM HIERARCHY ADAPTER GPU RESULT DETAIL
printf '%s\n' "${RESULTS[@]}"
exit $FAILED
