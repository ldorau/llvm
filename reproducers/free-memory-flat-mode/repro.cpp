// Smaller allocation variant of the GSD-12043 reproducer.
#include "sycl_memory_test.hpp"

int main(int argc, char **argv) {
  return free_memory_test::run(argc, argv, uint64_t{16} << 30);
}
