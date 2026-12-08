// GSD-12043: retain the reporter's 60-GiB allocation size.
#include "sycl_memory_test.hpp"

int main(int argc, char **argv) {
  return free_memory_test::run(argc, argv, uint64_t{60} << 30);
}
