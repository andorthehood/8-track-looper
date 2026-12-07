#pragma once

#include "config.h"

#include <array>
#include <cstddef>
#include <cstdint>

namespace looper
{
enum class TrackMode : uint8_t
{
    Playback,
    Overwrite,
    Overdub,
};

struct Controls
{
    std::array<float, config::kTrackCount> pots{};
    std::array<bool, config::kTrackCount> overwrite{};
    std::array<bool, config::kTrackCount> overdub{};
    bool length_down_held = false;
    bool length_up_held = false;
    bool length_down_pressed = false;
    bool length_up_pressed = false;
};

struct EngineSettings
{
    uint32_t sample_rate = config::kSampleRate;
    uint32_t initial_length_seconds = config::kStartupLengthSeconds;
};

struct EngineState
{
    uint32_t position = 0;
    uint32_t length_frames = 0;
    uint32_t initialized_frames = 0;
    uint32_t length_seconds = 0;
    std::array<TrackMode, config::kTrackCount> modes{};
    std::array<float, config::kTrackCount> playback_levels{};
    bool clipped = false;
    bool recording = false;
    float duck_gain = 1.0f;
};

// The caller supplies frame-interleaved storage and owns it for this lifetime.
// Construction initializes small state only; it never accesses the sample array.
// All methods that change the engine are called by the audio callback alone.
class Engine
{
  public:
    Engine(float* interleaved_samples,
           size_t capacity_frames,
           EngineSettings settings = {});

    void BeginBlock(const Controls& controls);
    float Process(float recording_input, float passthrough_input);
    EngineState GetState() const;

    // Signed loop-only mix from the last frame, after track volume/audition
    // gains and before live monitoring, master gain, protection, or ducking.
    float LoopMix() const { return last_loop_mix_; }

    // Future/uninitialized positions are logically silent even if SDRAM is stale.
    float ReadSample(uint32_t frame, size_t track) const;

  private:
    struct LinearRamp
    {
        float value = 1.0f;
        float target = 1.0f;
        float step = 0.0f;
        uint32_t remaining = 0;

        void Reset(float next);
        void Retarget(float next, uint32_t samples);
        float Next();
    };

    template<bool FreshFrame>
    float ProcessTracks(float* frame, float captured);

    void ChangeLength(uint32_t seconds, const Controls& controls);

    float* samples_;
    uint32_t sample_rate_;
    uint32_t length_seconds_;
    uint32_t length_frames_;
    uint32_t position_ = 0;
    uint32_t initialized_frames_ = 0;
    uint32_t audition_ramp_samples_;
    uint32_t duck_attack_samples_;
    uint32_t duck_release_samples_;
    uint32_t clip_hold_samples_;
    uint32_t clip_remaining_ = 0;
    float pot_step_;
    float playback_led_decay_;
    float last_loop_mix_ = 0.0f;
    bool recording_ = false;

    std::array<TrackMode, config::kTrackCount> modes_{};
    std::array<bool, config::kTrackCount> overwrite_inhibited_{};
    std::array<bool, config::kTrackCount> overdub_inhibited_{};
    std::array<float, config::kTrackCount> target_gains_{};
    std::array<float, config::kTrackCount> gains_{};
    std::array<float, config::kTrackCount> playback_levels_{};
    std::array<LinearRamp, config::kTrackCount> audition_{};
    LinearRamp duck_;
};
} // namespace looper
