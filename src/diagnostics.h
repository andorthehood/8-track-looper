#pragma once

#include <atomic>
#include <cstddef>
#include <cstdint>

#ifndef LOOPER_BENCHMARK
#define LOOPER_BENCHMARK 0
#endif

namespace looper
{
constexpr std::uint32_t kDebugMagic = 0x38544c50; // "8TLP"
constexpr std::uint32_t kDebugVersion = 1;
constexpr std::size_t kDebugWordCount = 15;

// External SWD protocol, version 1. Keep names, order, and 32-bit words stable.
struct DebugStatus
{
    volatile std::uint32_t sequence;
    volatile std::uint32_t magic;
    volatile std::uint32_t version;
    volatile std::uint32_t callback_count;
    volatile std::uint32_t max_callback_ticks;
    volatile std::uint32_t tick_hz;
    volatile std::uint32_t deadline_misses;
    volatile std::uint32_t benchmark_phase;
    volatile std::uint32_t length_frames;
    volatile std::uint32_t position;
    volatile std::uint32_t mode_bits;
    volatile std::uint32_t flags;
    volatile std::uint32_t led_updates;
    volatile std::uint32_t oled_updates;
    volatile std::uint32_t benchmark_enabled;
};
static_assert(sizeof(DebugStatus) == kDebugWordCount * sizeof(std::uint32_t),
              "Changing the SWD status layout requires a protocol version change");
static_assert(offsetof(DebugStatus, callback_count) == 3 * sizeof(std::uint32_t),
              "Keep version 1 counter offsets stable");
static_assert(offsetof(DebugStatus, benchmark_enabled) == 14 * sizeof(std::uint32_t),
              "Keep version 1 payload offsets stable");

// The diagnostic state is independent of the UI mailbox's publication cadence.
struct DiagnosticFrame
{
    std::uint32_t length_frames;
    std::uint32_t position;
    std::uint32_t mode_bits;
    std::uint32_t flags; // UI flags, plus armed_mode_bits in bits 8..23.
};

class Diagnostics
{
  public:
    void Init(std::uint32_t tick_hz, std::uint32_t sample_rate,
              std::uint32_t block_frames);
    std::uint32_t BeginBlock() const;
    void EndBlock(std::uint32_t started, std::uint32_t phase,
                  const DiagnosticFrame& frame);
    std::uint32_t CallbackCount() const { return callback_count_; }

    void RecordLedUpdate() { led_updates_.fetch_add(1, std::memory_order_relaxed); }
    void RecordOledUpdate() { oled_updates_.fetch_add(1, std::memory_order_relaxed); }

  private:
    void CaptureStatus(std::uint32_t phase, const DiagnosticFrame& frame);
    std::atomic<std::uint32_t> led_updates_{0};
    std::atomic<std::uint32_t> oled_updates_{0};
    std::uint32_t callback_count_ = 0;
    std::uint32_t maximum_ticks_ = 0;
    std::uint32_t deadline_misses_ = 0;
    std::uint32_t ticks_per_block_ = 0;
    std::uint32_t tick_hz_ = 0;
};
}

extern "C"
{
extern looper::DebugStatus looper_debug;
extern volatile std::uint32_t looper_debug_request;
}
