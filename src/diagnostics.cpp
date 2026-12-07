#include "diagnostics.h"

#include "daisy_core.h"
#include "sys/system.h"

#include <cassert>

// Non-cached one-shot copies for non-halting SWD reads. Audio/DMA buffers retain
// the SDK's own placement; no audio samples use these diagnostic windows.
extern "C"
{
looper::DebugStatus DTCM_MEM_SECTION looper_debug;
volatile std::uint32_t DTCM_MEM_SECTION looper_debug_request;
#if LOOPER_BENCHMARK
looper::BenchmarkDebugStatus DTCM_MEM_SECTION looper_benchmark_debug;
volatile std::uint32_t DTCM_MEM_SECTION looper_benchmark_request;
#endif
}

namespace looper
{
void Diagnostics::Init(std::uint32_t tick_hz, std::uint32_t sample_rate,
                       std::uint32_t block_frames)
{
    assert(tick_hz != 0 && sample_rate != 0 && block_frames != 0);
    tick_hz_ = tick_hz;
    ticks_per_block_ = static_cast<std::uint32_t>(
        static_cast<std::uint64_t>(tick_hz) * block_frames / sample_rate);
    callback_count_ = 0;
    maximum_ticks_ = 0;
    deadline_misses_ = 0;
    led_updates_.store(0, std::memory_order_relaxed);
    oled_updates_.store(0, std::memory_order_relaxed);
    looper_debug = DebugStatus{};
    looper_debug_request = 1;
#if LOOPER_BENCHMARK
    phases_.fill(PhaseMetrics{});
    ui_reads_.store(0, std::memory_order_relaxed);
    ui_publications_ = 0;
    looper_benchmark_debug = BenchmarkDebugStatus{};
    looper_benchmark_request = 0;
#endif
}

std::uint32_t Diagnostics::BeginBlock() const
{
    return daisy::System::GetTick();
}

void Diagnostics::CaptureStatus(std::uint32_t phase, const DiagnosticFrame& frame)
{
    ++looper_debug.sequence;
    __DMB();
    looper_debug.magic = kDebugMagic;
    looper_debug.version = kDebugVersion;
    looper_debug.callback_count = callback_count_;
    // Preserve v1 timing semantics: these include all preceding callbacks.
    looper_debug.max_callback_ticks = maximum_ticks_;
    looper_debug.tick_hz = tick_hz_;
    looper_debug.deadline_misses = deadline_misses_;
    looper_debug.benchmark_phase = phase;
    looper_debug.length_frames = frame.length_frames;
    looper_debug.position = frame.position;
    looper_debug.mode_bits = frame.mode_bits;
    looper_debug.flags = frame.flags;
    looper_debug.led_updates = led_updates_.load(std::memory_order_relaxed);
    looper_debug.oled_updates = oled_updates_.load(std::memory_order_relaxed);
    looper_debug.benchmark_enabled = LOOPER_BENCHMARK;
    __DMB();
    ++looper_debug.sequence;
    __DMB();
    looper_debug_request = 0;
}

void Diagnostics::EndBlock(std::uint32_t started, std::uint32_t phase,
                           const DiagnosticFrame& frame)
{
    ++callback_count_;
    if(looper_debug_request != 0)
        CaptureStatus(phase, frame);
    const auto elapsed = daisy::System::GetTick() - started;
    if(elapsed > maximum_ticks_)
        maximum_ticks_ = elapsed;
    if(elapsed >= ticks_per_block_)
        ++deadline_misses_;
#if LOOPER_BENCHMARK
    if(phase < phases_.size())
    {
        auto& metrics = phases_[phase];
        ++metrics.callback_count;
        metrics.sum_ticks += elapsed;
        if(elapsed > metrics.max_ticks)
            metrics.max_ticks = elapsed;
    }
    // Observer-only metric accumulation and freezing occur after the final
    // timing sample. They are identical across the compared benchmark images.
    if(looper_benchmark_request != 0)
        CaptureBenchmark(phase);
#endif
}

#if LOOPER_BENCHMARK
void Diagnostics::CaptureBenchmark(std::uint32_t phase)
{
    ++looper_benchmark_debug.sequence;
    __DMB();
    looper_benchmark_debug.magic = kBenchmarkDebugMagic;
    looper_benchmark_debug.version = kBenchmarkDebugVersion;
    looper_benchmark_debug.tick_hz = tick_hz_;
    looper_benchmark_debug.callback_count = callback_count_;
    looper_benchmark_debug.ui_publications = ui_publications_;
    looper_benchmark_debug.ui_reads = ui_reads_.load(std::memory_order_relaxed);
    looper_benchmark_debug.phase_count = kBenchmarkPhaseCount;
    looper_benchmark_debug.current_phase = phase;
    for(std::size_t i = 0; i < phases_.size(); ++i)
    {
        looper_benchmark_debug.phases[i].callback_count = phases_[i].callback_count;
        looper_benchmark_debug.phases[i].max_ticks = phases_[i].max_ticks;
        looper_benchmark_debug.phases[i].sum_ticks_low
            = static_cast<std::uint32_t>(phases_[i].sum_ticks);
        looper_benchmark_debug.phases[i].sum_ticks_high
            = static_cast<std::uint32_t>(phases_[i].sum_ticks >> 32);
    }
    __DMB();
    ++looper_benchmark_debug.sequence;
    __DMB();
    looper_benchmark_request = 0;
}
#endif
}
