Reproducers of wrong free memory reported for FLAT-mode tiles
=============================================================

In FLAT hierarchy mode on a 2-tile GPU (e.g. Intel Data Center GPU Max 1550),
allocating memory on tile 0 is reported as consumed on both tiles.

Files
-----
  orig.cpp       original SYCL reproducer (allocates 60 GiB on the given GPU)
  repro.cpp      the same program allocating 16 GiB, for smaller GPUs
  build.sh       original build and run script of the reporter
  bug_test.bats  original test of the reporter (needs the reporter's test
                 harness, so it is not run by run_all.sh)
  l0_probe.cpp   Level Zero probe: checks whether the driver supports the core
                 usable-memory extension and which Sysman device and memory
                 modules each GPU maps to
  run_all.sh     builds and runs all of the above and prints a summary

Running run_all.sh
------------------
The script can be run from any directory and takes no arguments. It builds
everything in a temporary directory, which is removed afterwards.

With an installed oneAPI compiler (icpx is picked automatically):

  source <oneAPI install dir>/setvars.sh
  ./reproducers/free-memory-flat-mode/run_all.sh

With a local build of this repository, from the repository root:

  PATH=$PWD/build/bin:$PATH LD_LIBRARY_PATH=$PWD/build/lib \
  L0_INCLUDE=$PWD/build/_deps/level-zero-loader-src/include CXX=clang++ \
  ./reproducers/free-memory-flat-mode/run_all.sh 2>&1 | tee run_all.log

L0_INCLUDE is only needed if the Level Zero development headers are not
installed system-wide.

Optional environment variables:
  CXX          SYCL compiler (default: icpx if found, otherwise clang++)
  HOST_CXX     compiler for the Level Zero probe (default: g++)
  L0_INCLUDE   directory containing level_zero/ze_api.h
  HIERARCHIES  hierarchy modes to test (default: "FLAT COMPOSITE")
  ADAPTERS     Level Zero adapter versions to test (default: "1 2")

Quickest run of the bug case only:

  HIERARCHIES=FLAT ADAPTERS=1 ./reproducers/free-memory-flat-mode/run_all.sh

Output
------
The script prints the probe output, the output of every run, and a summary
table. Each run is classified as:
  PASS       the drop in total free memory matched the allocation
  FAIL       the program's assertion failed (the bug)
  EXCEPTION  the free memory query threw, which is expected for tile 1 with
             the fix on drivers without the core usable-memory extension
  SKIP       the allocation did not fit on the GPU

The exit status is 0 if nothing failed and 1 otherwise.

Testing the fix
---------------
The bug only shows on a 2-tile GPU (e.g. Max 1550) in FLAT mode with a driver
that lacks the ZE_extension_device_usablemem_size_properties extension, such
as the 1146 LTS line. On such a machine l0_probe shows both tiles with the same
Sysman device handle and a single memory module.

To test the fix rather than reproduce the bug, the build used through PATH and
LD_LIBRARY_PATH must be built from the
URL0_Dont_count_shared_Sysman_memory_modules_for_every_FLAT_tile branch.
