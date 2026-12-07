#include "benchmark_workload.h"

namespace looper
{
std::uint32_t BenchmarkWorkload::Apply(Controls& controls,
                                     std::uint32_t callback_count)
{
    constexpr std::uint32_t blocks_per_second = config::kSampleRate / config::kBlockSize;
    constexpr std::uint32_t arming_end = blocks_per_second / 10;
    constexpr std::uint32_t first_lap_end = arming_end + kLengthSeconds * blocks_per_second;
    constexpr std::uint32_t playback_end = first_lap_end + 5 * blocks_per_second;
    constexpr std::uint32_t overwrite_end = playback_end + 5 * blocks_per_second;

    controls = Controls{};
    controls.pots.fill(1.0f);
    if(callback_count < arming_end)
        return static_cast<std::uint32_t>(BenchmarkPhase::Arming);
    if(callback_count < first_lap_end)
    {
        controls.overdub.fill(true);
        return static_cast<std::uint32_t>(BenchmarkPhase::FirstLapOverdub);
    }
    if(callback_count < playback_end)
        return static_cast<std::uint32_t>(BenchmarkPhase::Playback);
    if(callback_count < overwrite_end)
    {
        controls.overwrite.fill(true);
        return static_cast<std::uint32_t>(BenchmarkPhase::Overwrite);
    }
    controls.overdub.fill(true);
    return static_cast<std::uint32_t>(BenchmarkPhase::Overdub);
}
}
