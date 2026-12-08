#!/usr/bin/env bats
# CPU-only checks by default; the allocation matrix requires RUN_GPU_TESTS=1.

setup() {
	SRC_DIR="$BATS_TEST_DIRNAME"
	cat >"$BATS_TEST_TMPDIR/compiler" <<'SH'
#!/usr/bin/env bash
if [[ ${1:-} == --version ]]; then echo "fake compiler (runner test)"; exit 0; fi
probe=0
while (($#)); do
	case $1 in
		*/l0_probe.cpp) probe=1 ;;
		-o) shift; output=$1 ;;
	esac
	shift
done
if ((probe)); then source_file=probe; else source_file=sycl; fi
cp "$FAKE_DIR/$source_file" "$output"
chmod +x "$output"
SH
	cat >"$BATS_TEST_TMPDIR/probe" <<'SH'
#!/usr/bin/env bash
if [[ ${FAKE_PROBE_ERROR:-0} == 1 ]]; then
	echo "RESULT ERROR native API failed"; exit 2
fi
if [[ $1 == legacy && $ZES_ENABLE_SYSMAN != 1 ]] ||
   [[ $1 == standalone && $ZES_ENABLE_SYSMAN != 0 ]]; then
	echo "RESULT ERROR wrong Sysman mode"; exit 2
fi
echo "RESULT PROBE diagnostic completed"
SH
	cat >"$BATS_TEST_TMPDIR/sycl" <<'SH'
#!/usr/bin/env bash
if [[ $UR_LOADER_USE_LEVEL_ZERO_V2 != 0 || $SYCL_UR_USE_LEVEL_ZERO_V2 != 0 ||
      $UR_L0_ENABLE_SYSMAN_ENV_DEFAULT != 1 || $UR_L0_ENABLE_ZESINIT_DEFAULT != 0 ]]; then
	echo "RESULT ERROR wrong adapter or Sysman selection"; exit 2
fi
if [[ $1 == --list ]]; then
	echo "DEVICE_COUNT 2"; echo "RESULT LIST discovered"; exit 0
fi
case ${FAKE_RESULT:-PASS} in
	PASS) echo "RESULT PASS GPU=$1"; exit 0 ;;
	FAIL) echo "RESULT FAIL GPU=$1"; exit 1 ;;
	UNSUPPORTED) echo "RESULT UNSUPPORTED GPU=$1"; exit 77 ;;
	SKIP) echo "RESULT SKIP GPU=$1"; exit 78 ;;
	CRASH) echo "terminate called after throwing an exception"; exit 134 ;;
	NO_STATUS) exit 0 ;;
esac
SH
	chmod +x "$BATS_TEST_TMPDIR/compiler"
}

fake_runner() {
	env -u ZE_AFFINITY_MASK -u GPU_INDICES -u ALLOCATION_MIB \
		FAKE_DIR="$BATS_TEST_TMPDIR" CXX="$BATS_TEST_TMPDIR/compiler" \
		HOST_CXX="$BATS_TEST_TMPDIR/compiler" HIERARCHIES=FLAT ADAPTERS=1 \
		SYSMAN_MODES=legacy PROGRAMS=orig DISCOVERY_ONLY=0 \
		UR_LOADER_USE_LEVEL_ZERO_V2=1 \
		bash "$SRC_DIR/run_all.sh"
}

@test "accounting detects double, missing and wrong-tile charges without GiB rounding" {
	"${HOST_CXX:-g++}" -std=c++17 -Wall -Wextra -Werror \
		"$SRC_DIR/memory_accounting_test.cpp" -o "$BATS_TEST_TMPDIR/accounting"
	run "$BATS_TEST_TMPDIR/accounting"
	[ "$status" -eq 0 ]
}

@test "runner visits both tiles and overrides inherited adapter selection" {
	run fake_runner
	[ "$status" -eq 0 ]
	[[ "$output" == *"RESULT PASS GPU=0"* ]]
	[[ "$output" == *"RESULT PASS GPU=1"* ]]
}

@test "unsupported and allocation skips are incomplete, not passes or failures" {
	for result in UNSUPPORTED SKIP; do
		export FAKE_RESULT=$result
		run fake_runner
		[ "$status" -eq 77 ]
		[[ "$output" == *"RESULT $result GPU=0"* ]]
		[[ "$output" == *"RESULT $result GPU=1"* ]]
		[[ "$output" != *"NO_DEVICES"* ]]
	done
}

@test "assertion failures, crashes and missing status cannot pass" {
	for result in FAIL CRASH NO_STATUS; do
		export FAKE_RESULT=$result
		run fake_runner
		[ "$status" -eq 1 ]
	done
}

@test "native probe errors fail the matrix even if SYCL allocations pass" {
	export FAKE_PROBE_ERROR=1
	run fake_runner
	[ "$status" -eq 1 ]
	[[ "$output" == *"RESULT ERROR native API failed"* ]]
}

@test "real GSD-12043 allocation matrix" {
	[[ ${RUN_GPU_TESTS:-0} == 1 ]] || skip "set RUN_GPU_TESTS=1 on reserved GPUs"
	run bash "$SRC_DIR/run_all.sh"
	printf '%s\n' "$output"
	[ "$status" -ne 77 ] || skip "unsupported queries or unsuccessful allocations"
	[ "$status" -eq 0 ]
}
