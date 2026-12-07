#pragma once

#include "config.h"

#include <cassert>
#include <cstdint>

namespace looper
{
struct UiDue
{
    bool leds = false;
    bool oled = false;

    bool Any() const { return leds || oled; }
};

// Foreground-only deadlines. Late work is rendered once and rescheduled from
// now. Missed frames are skipped.
class ForegroundUiSchedule
{
  public:
    explicit ForegroundUiSchedule(
        std::uint32_t start_ms,
        std::uint32_t led_period_ms = 1000 / config::kLedUpdateHz,
        std::uint32_t oled_period_ms = 1000 / config::kOledUpdateHz)
        : led_time_(start_ms), oled_time_(start_ms),
          led_period_(led_period_ms), oled_period_(oled_period_ms)
    {
        assert(led_period_ != 0 && oled_period_ != 0);
    }

    UiDue Poll(std::uint32_t now_ms)
    {
        UiDue due;
        if(now_ms - led_time_ >= led_period_)
        {
            led_time_ = now_ms;
            due.leds = true;
        }
        if(now_ms - oled_time_ >= oled_period_)
        {
            oled_time_ = now_ms;
            due.oled = true;
        }
        return due;
    }

  private:
    std::uint32_t led_time_;
    std::uint32_t oled_time_;
    std::uint32_t led_period_;
    std::uint32_t oled_period_;
};

// Audio-callback-only publication cadence. Envelopes and controls continue at
// their original rates; only display formatting/publication is decimated.
class UiPublicationSchedule
{
  public:
    explicit UiPublicationSchedule(
        std::uint32_t sample_rate = config::kSampleRate,
        std::uint32_t block_frames = config::kBlockSize,
        std::uint32_t publication_hz = config::kLedUpdateHz)
        : sample_rate_(sample_rate),
          step_(PublicationStep(sample_rate, block_frames, publication_hz)),
          remaining_(sample_rate)
    {
    }

    bool ShouldPublish(std::uint32_t length_frames)
    {
        const bool changed = !initialized_ || length_frames != length_frames_;
        initialized_ = true;
        length_frames_ = length_frames;

        // The countdown represents a rational number of audio blocks. With
        // step <= sample_rate, subtraction avoids per-block division/modulus
        // and also avoids overflow even for large valid 32-bit sample rates.
        bool periodic = false;
        if(remaining_ > step_)
            remaining_ -= step_;
        else
        {
            remaining_ += sample_rate_ - step_;
            periodic = true;
        }
        // First/reset snapshots are immediate, without shifting the periodic
        // grid or delaying its next regular publication.
        return changed || periodic;
    }

  private:
    static std::uint32_t PublicationStep(std::uint32_t sample_rate,
                                         std::uint32_t block_frames,
                                         std::uint32_t publication_hz)
    {
        const auto step = static_cast<std::uint64_t>(block_frames) * publication_hz;
        assert(sample_rate != 0 && step != 0 && step <= sample_rate);
        return static_cast<std::uint32_t>(step);
    }

    std::uint32_t sample_rate_;
    std::uint32_t step_;
    std::uint32_t remaining_;
    std::uint32_t length_frames_ = 0;
    bool initialized_ = false;
};
}
