#pragma once

#include "config.h"

#include <cassert>
#include <cmath>

namespace looper
{
// Audio-rate peak follower for display only. Construction precomputes the
// release coefficient; processing neither changes audio nor clips meter peaks.
class LevelMeter
{
  public:
    explicit LevelMeter(float sample_rate = config::kSampleRate,
                        float release_seconds = config::kIoMeterReleaseSeconds)
    {
        assert(sample_rate > 0.0f);
        assert(release_seconds > 0.0f);
        release_coefficient_ = std::exp(-1.0f / (sample_rate * release_seconds));
    }

    float Process(float sample)
    {
        const float peak = std::fabs(sample);
        const float released = value_ * release_coefficient_;
        value_ = peak > released ? peak : released;
        if(value_ < config::kIoMeterSilenceThreshold)
            value_ = 0.0f;
        return value_;
    }

    float Value() const { return value_; }

    void Clear() { value_ = 0.0f; }

  private:
    float release_coefficient_ = 0.0f;
    float value_ = 0.0f;
};
} // namespace looper
