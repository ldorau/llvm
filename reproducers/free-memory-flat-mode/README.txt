GSD-12043: free memory on a two-tile PVC with an LTS driver
=========================================================

The affected configuration is an Intel Data Center GPU Max 1550 in FLAT
hierarchy mode. An allocation on tile 0 can reduce the reported free memory
of both tiles; an allocation on tile 1 can leave the reported values unchanged.
COMPOSITE mode is the whole-card control case.

These are hardened versions of the ticket's reproducers, not verbatim copies.
orig.cpp retains the original 60-GiB allocation; repro.cpp defaults to 16 GiB.
Both use sycl_memory_test.hpp and memory_accounting.hpp. They warm up the
target queue, touch the allocation, wait for completion, and check signed byte
deltas for every GPU, including recovery after free. Only the target device
may lose the allocation size; other devices must remain within tolerance.
This tests the tile-local expectation in the ticket's March 3 native-L0 log,
rather than only the aggregate reduction checked by the original program.

Run on an otherwise idle machine. Other processes' allocations and releases
can cause a failure; a FAIL alone does not identify the driver/runtime cause.
The default tolerance is 128 MiB per device, not integer-GiB rounding.

Files
-----
  orig.cpp                  60-GiB SYCL entry point
  repro.cpp                 16-GiB SYCL entry point
  sycl_memory_test.hpp       shared allocation and reporting implementation
  memory_accounting.hpp     signed, noise-tolerant per-device comparisons
  memory_accounting_test.cpp hardware-independent accounting regression tests
  l0_probe.cpp              read-only native topology and memory-module probe
  run_all.sh                build, probe, discover, and run the test matrix
  build.sh                  shortcut for orig / FLAT / v1 / legacy Sysman
  bug_test.bats              self-contained tests; GPU runs require opt-in

Build and run
-------------
Use a SYCL compiler and runtime built from the revision being investigated.
Cherry-picking a commit does not update installed libraries. Build both UR
Level Zero adapters if testing ADAPTERS="1 2", and ensure the selected runtime
and adapters come from that build. The runner does not prove library provenance.

With an installed oneAPI toolchain:

  source <oneAPI install dir>/setvars.sh
  bash reproducers/free-memory-flat-mode/run_all.sh

With a local build, from the repository root:

  set -o pipefail
  PATH=$PWD/build/bin:$PATH LD_LIBRARY_PATH=$PWD/build/lib \
  L0_INCLUDE=$PWD/build/_deps/level-zero-loader-src/include CXX=clang++ \
  bash reproducers/free-memory-flat-mode/run_all.sh 2>&1 | tee run_all.log

L0_INCLUDE accepts headers installed under level_zero/ or directly in the
given directory. L0_LIBDIR optionally selects the native probe's shared
Level Zero loader library directory (also used as its runtime search path).

The scripts work from any directory and build in a temporary directory.
They do not remove files from the caller's directory. Each probe/test process
has a timeout and core dumps are disabled.

Environment variables
---------------------
  CXX               SYCL compiler executable; default icpx, then clang++
  HOST_CXX          native probe compiler; default g++
  L0_INCLUDE        optional Level Zero header directory
  L0_LIBDIR         optional shared Level Zero loader directory
  HIERARCHIES       default "FLAT COMPOSITE"
  ADAPTERS          default "1 2"
  SYSMAN_MODES      default "legacy standalone"
  PROGRAMS          default "orig repro"
  GPU_INDICES       allocation targets; default every enumerated GPU
  ALLOCATION_MIB    override both entry points' allocation sizes
  TOLERANCE_MIB     per-device tolerance; default 128
  TIMEOUT_SECONDS   per-process limit; default 180
  DISCOVERY_ONLY    set to 1 to run only probes and device discovery

Both adapter-selection variables are set explicitly for each run. Legacy
Sysman uses ZES_ENABLE_SYSMAN=1; standalone uses zesInit and UUID mapping.
The UR initialization settings are set to match. Unset ZE_AFFINITY_MASK:
hiding a tile defeats the intended topology test. GPU_INDICES limits which
devices receive allocations without hiding their peers from the queries.
The runtime conservatively rejects ambiguous masked roots, including independent
single-tile GPUs when the available topology cannot prove they are whole cards.
Removing this check would re-enable incorrect reporting for hidden FLAT peers.

Start without allocating device memory:

  DISCOVERY_ONLY=1 bash reproducers/free-memory-flat-mode/run_all.sh

Then exercise both tiles through the ticket's legacy Sysman path:

  HIERARCHIES=FLAT SYSMAN_MODES=legacy ADAPTERS=1 PROGRAMS=orig \
  bash reproducers/free-memory-flat-mode/run_all.sh

Standalone binaries accept:

  orig.x --list
  orig.x GPU_INDEX [allocation_MiB [tolerance_MiB]]
  l0_probe [legacy|standalone]

Interpretation
--------------
  PASS         allocation affected only the target and recovered within tolerance
  FAIL         incorrect per-device delta or recovery (also check for other users)
  ERROR        API failure, unexpected exception, crash, timeout, or bad protocol
  UNSUPPORTED  free-memory aspect or native diagnostic capability unavailable
  SKIP         allocation failed; no accounting result
  LIST         device discovery succeeded; no allocation attempted
  PROBE        native diagnostics succeeded; no allocation attempted

The runner exits 1 on a failed test/build or execution error, 77 when there
are unsupported/skipped cases but no failures, and 0 when all requested cases
complete. Invalid runner configuration exits 2. DISCOVERY_ONLY success is
not an allocation-accounting pass. Programs use 0/PASS, 1/FAIL, 2/ERROR,
77/UNSUPPORTED and 78/SKIP; stdout is unbuffered and status is machine-readable.

On the old driver described in the ticket, Sysman can expose only one unscoped
module for both tiles. With df97ab54dfb1 (or its equivalent), free_memory may
correctly be unsupported on BOTH FLAT tiles. The test reports this without
allocating and exits 77, rather than calling it a pass or a failure. This
validates neither numerical reporting nor a complete driver-side resolution:
the runtime fix avoids returning data it cannot attribute to a tile.

If the driver exposes reliable per-tile data, allocations on tile 0 and tile 1
should each pass. Whole-card COMPOSITE queries should remain usable; an
UNSUPPORTED result there needs investigation, not dismissal as the FLAT case.
A newer driver's core usable-memory query can bypass the Sysman fallback.
The native probe prints the advertised extension and, when supported by the
headers, queries it. Native diagnostics do not prove which path SYCL used.

The probe never allocates; it is not the allocation-based native-L0 reproducer
described in the ticket. Legacy handles can differ even when tiles share a
PCI function. Standalone Sysman handles may be shared. Compare PCI addresses,
subdevice counts, IDs and module onSubdevice flags, not handle equality alone.
An unscoped module's subdeviceId is not a valid tile ID.

Local checks
------------
  g++ -std=c++17 memory_accounting_test.cpp -o /tmp/memory_accounting_test
  /tmp/memory_accounting_test
  bats bug_test.bats

The Bats suite runs CPU-only checks by default. Set RUN_GPU_TESTS=1 to include
the real runner; unsupported/skipped hardware coverage is reported as a skip.
Do not opt in on a busy/shared machine without reserving the target GPUs.

Direct UR integration coverage
------------------------------
The adapter regression test also calls UR_DEVICE_INFO_GLOBAL_MEM_FREE
directly, making both the size/support query and the value query even when
the first reports unsupported. It checks legacy FLAT tiles with unscoped
modules, a FLAT root with ZE_AFFINITY_MASK=0, COMPOSITE partitioned tiles,
and a COMBINED whole-card device imported from its native handle.

For an existing standalone UR build with tests enabled (here build-ur), run
from the repository root:

  cmake --build build-ur --target free_memory_info-test sysman_free_memory-test
  build/bin/llvm-lit -a \
    build-ur/test/adapters/level_zero/urDeviceGetInfoFreeMemory.cpp \
    build-ur/test/adapters/level_zero/sysman_free_memory.cpp

Enable UR_BUILD_ADAPTER_L0 and UR_BUILD_ADAPTER_L0_V2 in that build to cover
both adapters. The LIT test starts separate processes for legacy/standalone
Sysman and FLAT/COMPOSITE/COMBINED modes; it controls the affinity mask itself.
This does not change the run_all.sh command or its allocation-based matrix.

These UR tests allocate no device memory. The legacy whole-card and partition
checks verify query support against native Sysman module ownership and bound
reported free memory by the UR capacity. They do not compare separate live
free-memory snapshots, which can change during parallel GPU tests. Exact
module sums are checked by the hardware-independent unit tests; allocation
accounting remains covered by the manual reproducers on an idle GPU.

Inspect the -a output, not just LIT's final PASS: unavailable adapter versions
and unsupported topologies are skipped explicitly. COMBINED requires Level
Zero 1.7 root-device support. Single-tile GPUs cannot validate the two-tile
cases. Drivers with the core usable-memory extension bypass Sysman, so the
legacy ownership-rejection tests skip there. Such skips are not evidence
that the Sysman fallback was exercised.
