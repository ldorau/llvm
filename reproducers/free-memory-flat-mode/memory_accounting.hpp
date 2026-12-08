// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#pragma once

#include <cstddef>
#include <cstdint>
#include <limits>
#include <stdexcept>
#include <vector>

namespace free_memory_test {

inline int64_t delta(uint64_t Before, uint64_t After) {
  constexpr auto Max =
      static_cast<uint64_t>(std::numeric_limits<int64_t>::max());
  if (Before > Max || After > Max)
    throw std::runtime_error("free-memory value exceeds the signed byte range");
  return static_cast<int64_t>(Before) - static_cast<int64_t>(After);
}

inline bool check(const std::vector<uint64_t> &Before,
                  const std::vector<uint64_t> &After, size_t Target,
                  uint64_t Allocation, uint64_t Tolerance) {
  if (Before.size() != After.size() || Target >= Before.size() ||
      Allocation > static_cast<uint64_t>(std::numeric_limits<int64_t>::max()))
    throw std::invalid_argument("invalid memory-accounting inputs");
  for (size_t I = 0; I < Before.size(); ++I) {
    const int64_t Actual = delta(Before[I], After[I]);
    const int64_t Expected = I == Target ? static_cast<int64_t>(Allocation) : 0;
    // Unsigned subtraction avoids overflow even for negative deltas.
    const uint64_t Error = Actual >= Expected
                               ? uint64_t(Actual) - uint64_t(Expected)
                               : uint64_t(Expected) - uint64_t(Actual);
    if (Error > Tolerance)
      return false;
  }
  return true;
}

} // namespace free_memory_test
