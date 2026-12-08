#
# |\/|  _. ._   _|  _. _|_  _  ._     |_   _  o |  _  ._ ._  |  _. _|_  _
# |  | (_| | | (_| (_|  |_ (_) | \/   |_) (_) | | (/_ |  |_) | (_|  |_ (/_
#                                /                       |
#
source utils/set_env.bash

setup(){
    source utils/set_test_env.bash #Define ${BATS_TEST_LOG} variable
    load ${ATH_ROOT}/utils/common_functions.bash
    load_oneapi
}

#
# | |  _  _  ._    _  _   _|  _
# |_| _> (/_ |    (_ (_) (_| (/_
#

# high level: sycl::ext::intel::info::device::free_memory is broken for ZE_FLAT_DEVICE_HIERARCHY=FLAT
# For the case of allocating on device 0, it acts like it allocates on both 0 and 1 (in flat mode, COMPOSITE is fine)
# if we pass in "1" to allocate on the second device, it reports as though no memory was allocated
# if we pass in "2" to allocate on the third device, it reports as through devices 2 and 3 had 60 GiB allocated on them

# See https://community.intel.com/t5/GPU-Compute-Software/SYCL-device-info-free-memory-wrong-on-2-stack-PVC1550-GPU/td-p/1645347

@test "${_self}" {
  test_init
  icpx -fsycl orig.cpp -o program.x
  ZE_FLAT_DEVICE_HIERARCHY=FLAT ./program.x 0
}

