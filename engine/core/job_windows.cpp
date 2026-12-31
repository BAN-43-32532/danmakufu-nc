module;
#include <version>
#include <windows.h>
module dnc.engine.core.job;
import std;

namespace ranges = std::ranges;

namespace engine::jobs::detail {
[[nodiscard]] auto topology() -> Topology {
  Topology   result;
  DWORD_PTR  proc_mask{}, sys_mask{};
  bool const has_affinity = GetProcessAffinityMask(GetCurrentProcess(), &proc_mask, &sys_mask) != 0 && proc_mask != 0;
  std::vector<USHORT> groups;
  if (has_affinity) {
    USHORT group_count{};
    GetProcessGroupAffinity(GetCurrentProcess(), &group_count, nullptr);
    if (group_count > 0) {
      groups.resize(group_count);
      if (!GetProcessGroupAffinity(GetCurrentProcess(), &group_count, groups.data())) groups.clear();
    }
  }
  ULONG bytes{};
  GetSystemCpuSetInformation(nullptr, 0, &bytes, GetCurrentProcess(), 0);
  std::vector<std::byte> storage(bytes);
  if (
    bytes
    && GetSystemCpuSetInformation(
      reinterpret_cast<PSYSTEM_CPU_SET_INFORMATION>(storage.data()), bytes, &bytes, GetCurrentProcess(), 0
    )
  ) {
    std::set<BYTE>  classes;
    std::set<DWORD> cores;
    for (std::size_t pos = 0; pos + sizeof(SYSTEM_CPU_SET_INFORMATION) <= bytes;) {
      auto const* info = reinterpret_cast<SYSTEM_CPU_SET_INFORMATION const*>(storage.data() + pos);
      if (!info->Size || info->Size > bytes - pos) break;
      pos += info->Size;
      if (info->Type != CpuSetInformation) continue;
      auto const& cpu = info->CpuSet;
      if (cpu.Allocated && !cpu.AllocatedToTargetProcess) continue;
      if (has_affinity) {
        bool const in_group = groups.empty() ? (cpu.Group == 0) : ranges::contains(groups, cpu.Group);
        if (!in_group || cpu.LogicalProcessorIndex >= sizeof(DWORD_PTR) * 8) continue;
        if ((proc_mask & (DWORD_PTR{1} << cpu.LogicalProcessorIndex)) == 0) continue;
      }
      ++result.logical;
      if (classes.empty() || cpu.EfficiencyClass > *classes.rbegin()) {
        cores.clear();
        result.preferred.clear();
      }
      classes.insert(cpu.EfficiencyClass);
      if (cpu.EfficiencyClass == *classes.rbegin()) {
        cores.insert(static_cast<DWORD>(cpu.Group) * 256u + cpu.CoreIndex);
        result.preferred.push_back(static_cast<std::uint32_t>(cpu.Id));
      }
    }
    if (result.logical) {
      result.performance = ranges::max(1u, static_cast<std::uint32_t>(cores.size()));
      result.classes     = ranges::max(1u, static_cast<std::uint32_t>(classes.size()));
      if (result.classes < 2) result.preferred.clear();
    }
  }
  if (!result.logical) {
    auto const active =
      has_affinity ? static_cast<DWORD>(std::popcount(proc_mask)) : GetActiveProcessorCount(ALL_PROCESSOR_GROUPS);
    result.logical     = ranges::max(1u, static_cast<std::uint32_t>(active));
    result.performance = result.logical;
    result.classes     = 1;
  }
  return result;
}

[[nodiscard]] auto apply([[maybe_unused]] Topology const& cpu) noexcept -> ThreadPolicy {
  THREAD_POWER_THROTTLING_STATE policy{
    THREAD_POWER_THROTTLING_CURRENT_VERSION, THREAD_POWER_THROTTLING_EXECUTION_SPEED, 0
  };
  auto const current = GetCurrentThread();
  static_assert(sizeof(ULONG) == sizeof(std::uint32_t));
  return {
    SetThreadInformation(current, ThreadPowerThrottling, &policy, sizeof(policy)) != 0,
    !cpu.preferred.empty()
      && SetThreadSelectedCpuSets(
           current, reinterpret_cast<ULONG const*>(cpu.preferred.data()), static_cast<ULONG>(cpu.preferred.size())
         ) != 0
  };
}

auto name_worker(bool) noexcept -> void {}
}  // namespace engine::jobs::detail
