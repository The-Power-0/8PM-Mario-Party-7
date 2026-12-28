#include "thread_placement.hpp"

#include "diag.hpp"

#include <atomic>

#ifdef _WIN32
#include <windows.h>

#include <algorithm>
#include <cstdio>
#include <vector>
#endif

namespace gp7 {
namespace {
std::atomic<bool> s_on{false};
#ifdef _WIN32
std::atomic<bool> s_guest_placed{false};
#endif
} // namespace

void SetThreadPlacement(bool on) { s_on.store(on, std::memory_order_relaxed); }

#ifdef _WIN32
namespace {

struct PhysicalCore {
  WORD group;
  KAFFINITY mask;  // its logical CPUs
  BYTE efficiency; // higher is faster (P-cores on hybrid CPUs)
};

// The cores the guest and the GPU thread get, in that order; empty when there
// aren't two to give.
std::vector<PhysicalCore> ChooseCores() {
  DWORD size = 0;
  GetLogicalProcessorInformationEx(RelationProcessorCore, nullptr, &size);
  if (size == 0)
    return {};
  std::vector<unsigned char> buffer(size);
  if (!GetLogicalProcessorInformationEx(
          RelationProcessorCore, reinterpret_cast<SYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX *>(buffer.data()),
          &size))
    return {};

  // Only cores the process may use, in the group it runs in.
  GROUP_AFFINITY current{};
  if (!GetThreadGroupAffinity(GetCurrentThread(), &current))
    return {};
  DWORD_PTR process_mask = 0, system_mask = 0;
  if (!GetProcessAffinityMask(GetCurrentProcess(), &process_mask, &system_mask) || process_mask == 0)
    process_mask = ~DWORD_PTR{0};  // several groups: GetProcessAffinityMask reports 0

  std::vector<PhysicalCore> cores;
  for (DWORD offset = 0; offset < size;) {
    const auto *entry = reinterpret_cast<const SYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX *>(buffer.data() + offset);
    offset += entry->Size;
    if (entry->Relationship != RelationProcessorCore || entry->Processor.GroupCount != 1)
      continue;
    const GROUP_AFFINITY &g = entry->Processor.GroupMask[0];
    if (g.Group != current.Group || (g.Mask & process_mask) != g.Mask)
      continue;
    cores.push_back({g.Group, g.Mask, entry->Processor.EfficiencyClass});
  }
  if (cores.empty())
    return {};
  const BYTE fastest = std::max_element(cores.begin(), cores.end(), [](auto &a, auto &b) {
                         return a.efficiency < b.efficiency;
                       })->efficiency;
  std::erase_if(cores, [fastest](const PhysicalCore &c) { return c.efficiency != fastest; });
  // Core 0 takes most device interrupts; leave it out when there is a choice.
  if (cores.size() > 2)
    std::erase_if(cores, [](const PhysicalCore &c) { return c.group == 0 && (c.mask & 1); });
  if (cores.size() < 2)
    return {};
  cores.resize(2);
  return cores;
}

const std::vector<PhysicalCore> &Cores() {
  static const std::vector<PhysicalCore> cores = ChooseCores();
  return cores;
}

} // namespace

std::uint64_t ProcessCpuMask() {
  DWORD_PTR process_mask = 0, system_mask = 0;
  if (!GetProcessAffinityMask(GetCurrentProcess(), &process_mask, &system_mask))
    return 0;
  return process_mask;  // 0 when the process runs in several groups
}

std::uint64_t BackgroundCpuMask() {
  if (!s_on.load(std::memory_order_relaxed) || GetActiveProcessorGroupCount() != 1)
    return 0;
  const auto &cores = Cores();
  if (cores.size() < 2)
    return 0;
  return ProcessCpuMask() & ~static_cast<std::uint64_t>(cores[0].mask | cores[1].mask);
}

void KeepThisThreadOffGameCores() {
  static thread_local bool done = false;
  if (done || !s_guest_placed.load(std::memory_order_acquire))
    return;
  done = true;
  if (const std::uint64_t mask = BackgroundCpuMask())
    SetThreadAffinityMask(GetCurrentThread(), static_cast<DWORD_PTR>(mask));
}

bool PlaceThisThread(ThreadRole role) {
  // Not only when pinning: a thread Windows may put on an efficiency core is slow either way.
  diag::DisableThreadPowerThrottling(role == ThreadRole::Guest ? "guest" : "GPU");
  if (!s_on.load(std::memory_order_relaxed))
    return false;
  const auto &cores = Cores();
  if (cores.size() < 2)
    return false;
  const PhysicalCore &core = cores[role == ThreadRole::Guest ? 0 : 1];
  GROUP_AFFINITY affinity{};
  affinity.Group = core.group;
  affinity.Mask = core.mask;
  if (!SetThreadGroupAffinity(GetCurrentThread(), &affinity, nullptr)) {
    std::fprintf(stderr, "[native] can't move the %s thread to its core (error %lu)\n",
                 role == ThreadRole::Guest ? "guest" : "GPU", GetLastError());
    return false;
  }
  const bool raised = BackgroundCpuMask() != 0 &&
                      SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_ABOVE_NORMAL);
  std::fprintf(stderr, "[native] %s thread on the core with logical CPUs mask 0x%llX (group %u)%s\n",
               role == ThreadRole::Guest ? "guest" : "GPU", static_cast<unsigned long long>(core.mask),
               static_cast<unsigned>(core.group), raised ? ", above normal priority" : "");
  if (role == ThreadRole::Guest)
    s_guest_placed.store(true, std::memory_order_release);
  return true;
}
#else
std::uint64_t ProcessCpuMask() { return 0; }
std::uint64_t BackgroundCpuMask() { return 0; }
void KeepThisThreadOffGameCores() {}

bool PlaceThisThread(ThreadRole role) {
  diag::DisableThreadPowerThrottling(role == ThreadRole::Guest ? "guest" : "GPU");
  return false;
}
#endif

} // namespace gp7
