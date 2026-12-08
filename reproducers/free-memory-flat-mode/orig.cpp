#include <cstdio>
#include <cstdlib>
#include <vector>
#include <sycl/sycl.hpp>

int main(int argc, char ** argv)
{
    if(argc <= 1) throw std::runtime_error("not enough arguments");
    int gpu_idx = atoi(argv[1]);

    std::vector<sycl::device> gpus_all = sycl::device::get_devices(sycl::info::device_type::gpu);
    std::vector<sycl::device> gpus_levelzero;
    for(sycl::device & gpu : gpus_all)
    {
        if(gpu.get_backend() == sycl::backend::ext_oneapi_level_zero)
        {
            gpus_levelzero.push_back(gpu);
        }
    }

    printf("There are %zu levelzero GPUs\n", gpus_levelzero.size());
    size_t total_mem = 0;
    for(size_t i = 0; i < gpus_levelzero.size(); i++)
    {
        sycl::device & d = gpus_levelzero[i];
        size_t mem_capacity = d.get_info<sycl::info::device::global_mem_size>();
        size_t mem_free = d.get_info<sycl::ext::intel::info::device::free_memory>();
        printf("  GPU %2zu: capacity = %12zu B = %6zu GiB, free = %12zu B = %6zu GiB\n", i, mem_capacity, mem_capacity / (1024 * 1024 * 1024), mem_free, mem_free / (1024 * 1024 * 1024));
	total_mem += mem_free / (1024 * 1024 * 1024);
    }

    sycl::queue q(gpus_levelzero[gpu_idx]);

    size_t allocsize = (size_t{60} << 30);
    void * ptr = sycl::malloc_device(allocsize, q);
    printf("Allocated on GPU %2d: %zu B = %zu GiB, ptr = %p\n", gpu_idx, allocsize, allocsize / (1024 * 1024 * 1024), ptr);
    size_t total_free_mem = 0;
    printf("Current free memory:\n");
    for(size_t i = 0; i < gpus_levelzero.size(); i++)
    {
        sycl::device & d = gpus_levelzero[i];
        size_t mem_free = d.get_info<sycl::ext::intel::info::device::free_memory>();
        printf("  GPU %2zu: free = %12zu B = %6zu GiB\n", i, mem_free, mem_free / (1024 * 1024 * 1024));
	total_free_mem += mem_free / (1024 * 1024 * 1024);
    }
    printf("Amount allocated: %lu GiB. (Total free memory from before allocation - Total free memory after allocation) - (amount allocated) (Should be 0): %lu)\n",
	   allocsize / (1024 * 1024 * 1024),
	   (total_mem-total_free_mem)-(allocsize / (1024 * 1024 * 1024)) );
    fflush(stdout);
    assert( (total_mem-total_free_mem)-(allocsize / (1024 * 1024 * 1024)) == 0 );

    sycl::free(ptr, q);
    printf("Memory freed\n");

    printf("Current free memory:\n");
    for(size_t i = 0; i < gpus_levelzero.size(); i++)
    {
        sycl::device & d = gpus_levelzero[i];
        size_t mem_free = d.get_info<sycl::ext::intel::info::device::free_memory>();
        printf("  GPU %2zu: free = %12zu B = %6zu GiB\n", i, mem_free, mem_free / (1024 * 1024 * 1024));
    }

    return 0;
}
