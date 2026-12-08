// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#include "memory_accounting.hpp"
#include <cassert>

int main() {
  using free_memory_test::check;
  constexpr uint64_t GiB = uint64_t{1} << 30;
  constexpr uint64_t Tolerance = uint64_t{128} << 20;
  const std::vector<uint64_t> Before{63 * GiB, 63 * GiB};
  assert(check(Before, {3 * GiB, 63 * GiB}, 0, 60 * GiB, Tolerance));
  assert(check(Before, {63 * GiB, 3 * GiB}, 1, 60 * GiB, Tolerance));
  assert(!check(Before, {3 * GiB, 3 * GiB}, 0, 60 * GiB, Tolerance));
  assert(!check(Before, Before, 1, 60 * GiB, Tolerance));
  assert(!check(Before, {3 * GiB, 63 * GiB}, 1, 60 * GiB, Tolerance));
  assert(
      check(Before, {3 * GiB - 4096, 63 * GiB + 4096}, 0, 60 * GiB, Tolerance));
  assert(check(Before, {63 * GiB + 4096, 63 * GiB - 4096}, 0, 0, Tolerance));
  assert(!check(Before, {3 * GiB, 63 * GiB}, 0, 0, Tolerance));
  assert(check({60 * GiB, 63 * GiB}, {0, 63 * GiB}, 0, 60 * GiB, 0));
}
