// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#pragma once

#include "memory_accounting.hpp"
#include <sycl/sycl.hpp>

#include <charconv>
#include <cstdio>
#include <iostream>
#include <string>

namespace free_memory_test {

constexpr uint64_t MiB = uint64_t{1} << 20;

inline int finish(int Code, const char *Status, const std::string &Message) {
  std::cout << "RESULT " << Status << " " << Message << std::endl;
  return Code;
}

inline uint64_t number(const char *Text) {
  const std::string Value(Text);
  uint64_t Result = 0;
  const auto Parsed =
      std::from_chars(Value.data(), Value.data() + Value.size(), Result);
  if (Parsed.ec != std::errc{} || Parsed.ptr != Value.data() + Value.size())
    throw std::invalid_argument("invalid nonnegative integer: " + Value);
  return Result;
}

inline uint64_t bytes(const char *Text) {
  auto Value = number(Text);
  if (Value > uint64_t(std::numeric_limits<int64_t>::max()) / MiB ||
      Value > std::numeric_limits<size_t>::max() / MiB)
    throw std::invalid_argument("MiB value is too large");
  return Value * MiB;
}

inline std::vector<uint64_t> snapshot(const std::vector<sycl::device> &Devices,
                                      const char *Label) {
  std::vector<uint64_t> Values;
  for (size_t I = 0; I < Devices.size(); ++I) {
    auto Value =
        Devices[I].get_info<sycl::ext::intel::info::device::free_memory>();
    std::cout << Label << " GPU=" << I << " free_bytes=" << Value << '\n';
    Values.push_back(Value);
  }
  return Values;
}

inline void printDeltas(const std::vector<uint64_t> &Before,
                        const std::vector<uint64_t> &After, const char *Label) {
  for (size_t I = 0; I < Before.size(); ++I)
    std::cout << Label << " GPU=" << I
              << " consumed_bytes=" << delta(Before[I], After[I]) << '\n';
}

inline int run(int Argc, char **Argv, uint64_t DefaultAllocation) {
  std::setvbuf(stdout, nullptr, _IONBF, 0);
  try {
    const bool List = Argc == 2 && std::string(Argv[1]) == "--list";
    if (!List && (Argc < 2 || Argc > 4))
      return finish(
          2, "ERROR",
          "usage: program --list | GPU [allocation_MiB [tolerance_MiB]]");

    uint64_t Target = List ? 0 : number(Argv[1]);
    uint64_t Allocation = Argc > 2 ? bytes(Argv[2]) : DefaultAllocation;
    uint64_t Tolerance = Argc > 3 ? bytes(Argv[3]) : 128 * MiB;
    if (!List && (Allocation == 0 || Tolerance >= Allocation / 2))
      return finish(2, "ERROR", "allocation must exceed twice the tolerance");

    std::vector<sycl::device> Devices;
    for (const auto &Device :
         sycl::device::get_devices(sycl::info::device_type::gpu))
      if (Device.get_backend() == sycl::backend::ext_oneapi_level_zero)
        Devices.push_back(Device);
    std::cout << "DEVICE_COUNT " << Devices.size() << '\n';
    for (size_t I = 0; I < Devices.size(); ++I)
      std::cout << "DEVICE " << I << " "
                << Devices[I].get_info<sycl::info::device::name>()
                << " capacity_bytes="
                << Devices[I].get_info<sycl::info::device::global_mem_size>()
                << '\n';
    if (Devices.empty())
      return finish(2, "ERROR", "no Level Zero GPUs");
    if (List)
      return finish(0, "LIST", "device discovery only; no allocations");
    if (Target >= Devices.size())
      return finish(2, "ERROR", "GPU index out of range");

    bool Supported = true;
    for (size_t I = 0; I < Devices.size(); ++I) {
      const bool HasMemory =
          Devices[I].has(sycl::aspect::ext_intel_free_memory);
      std::cout << "SUPPORT GPU=" << I << " free_memory=" << HasMemory << '\n';
      Supported &= HasMemory;
    }
    if (!Supported)
      return finish(77, "UNSUPPORTED",
                    "free_memory aspect absent; allocation accounting not run");

    sycl::queue Queue(Devices[Target], [](sycl::exception_list Exceptions) {
      for (const auto &Exception : Exceptions)
        std::rethrow_exception(Exception);
    });
    auto Allocate = [&](size_t Size) -> void * {
      try {
        return sycl::malloc_device(Size, Queue);
      } catch (const sycl::exception &Exception) {
        if (Exception.code() !=
            sycl::make_error_code(sycl::errc::memory_allocation))
          throw;
        std::cerr << "Allocation failed: " << Exception.what() << '\n';
        return nullptr;
      }
    };

    // Initialize the queue's allocation/fill machinery before the baseline.
    void *Warmup = Allocate(4096);
    if (!Warmup)
      return finish(78, "SKIP", "warm-up allocation failed");
    try {
      Queue.memset(Warmup, 0xa5, 4096).wait_and_throw();
    } catch (...) {
      sycl::free(Warmup, Queue);
      throw;
    }
    sycl::free(Warmup, Queue);
    const auto Before = snapshot(Devices, "BEFORE");

    std::cout << "ALLOCATE GPU=" << Target << " bytes=" << Allocation
              << " tolerance_bytes=" << Tolerance << '\n';
    void *Pointer = Allocate(Allocation);
    if (!Pointer)
      return finish(78, "SKIP",
                    "device allocation failed; not an accounting pass");
    bool Correct = false;
    try {
      // Touch the allocation and wait before querying physical memory usage.
      Queue.memset(Pointer, 0xa5, Allocation).wait_and_throw();
      const auto After = snapshot(Devices, "AFTER");
      printDeltas(Before, After, "DELTA");
      Correct = check(Before, After, Target, Allocation, Tolerance);
    } catch (...) {
      sycl::free(Pointer, Queue);
      throw;
    }
    sycl::free(Pointer, Queue);
    const auto Freed = snapshot(Devices, "FREED");
    printDeltas(Before, Freed, "REMAINING");
    const bool Recovered = check(Before, Freed, Target, 0, Tolerance);
    if (!Correct || !Recovered)
      return finish(1, "FAIL",
                    "per-device accounting or recovery exceeded tolerance; "
                    "exclude concurrent GPU activity before diagnosing a bug");
    return finish(0, "PASS",
                  "allocation charged once to the target and recovered");
  } catch (const sycl::exception &Exception) {
    return finish(2, "ERROR", std::string("SYCL: ") + Exception.what());
  } catch (const std::exception &Exception) {
    return finish(2, "ERROR", Exception.what());
  }
}

} // namespace free_memory_test
