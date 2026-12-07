#include "engine.h"

#include <cassert>
#include <cmath>
#include <limits>

namespace looper
{
namespace
{
float Clamp(float value, float minimum, float maximum)
{
    return value < minimum ? minimum : (value > maximum ? maximum : value);
}

uint32_t RampSamples(float seconds, uint32_t sample_rate)
{
    const uint32_t count = static_cast<uint32_t>(seconds * sample_rate + 0.5f);
    return count == 0 ? 1 : count;
}
} // namespace

void Engine::LinearRamp::Reset(float next)
{
    value = target = next;
    step = 0.0f;
    remaining = 0;
}

void Engine::LinearRamp::Retarget(float next, uint32_t samples)
{
    // Stable targets do not restart ramps when effective capture requests change.
    if(next == target)
        return;
    target = next;
    remaining = samples;
    step = (target - value) / static_cast<float>(samples);
}

float Engine::LinearRamp::Next()
{
    if(remaining != 0)
    {
        value += step;
        if(--remaining == 0)
            value = target;
    }
    return value;
}

Engine::Engine(float* interleaved_samples,
               size_t capacity_frames,
               EngineSettings settings)
    : samples_(interleaved_samples),
      sample_rate_(settings.sample_rate),
      length_seconds_(settings.initial_length_seconds),
      length_frames_(settings.sample_rate * settings.initial_length_seconds),
      audition_ramp_samples_(RampSamples(config::kAuditionRampSeconds,
                                        settings.sample_rate)),
      duck_attack_samples_(RampSamples(config::kDuckAttackSeconds,
                                      settings.sample_rate)),
      duck_release_samples_(RampSamples(config::kDuckReleaseSeconds,
                                       settings.sample_rate)),
      clip_hold_samples_(static_cast<uint32_t>(
          static_cast<uint64_t>(settings.sample_rate) * config::kClipHoldMs / 1000)),
      pot_step_(1.0f - std::exp(-1.0f / (settings.sample_rate
                                        * config::kPotSmoothingSeconds))),
      playback_led_decay_(std::exp(-1.0f / (settings.sample_rate
                                            * config::kPlaybackLedReleaseSeconds)))
{
    assert(samples_ != nullptr);
    assert(sample_rate_ != 0);
    assert(sample_rate_ <= std::numeric_limits<uint32_t>::max()
                               / config::kMaxLengthSeconds);
    assert(length_seconds_ >= config::kMinLengthSeconds
           && length_seconds_ <= config::kMaxLengthSeconds);
    assert(capacity_frames >= static_cast<uint64_t>(sample_rate_)
                                  * config::kMaxLengthSeconds);
    (void)capacity_frames;

    // Require each effective capture request to be observed inactive before its
    // first hold. The controller handles physical key and gate debouncing.
    overwrite_inhibited_.fill(true);
    overdub_inhibited_.fill(true);
    modes_.fill(TrackMode::Playback);
}

void Engine::ChangeLength(uint32_t seconds, const Controls& controls)
{
    length_seconds_ = seconds;
    length_frames_ = sample_rate_ * seconds;
    position_ = 0;
    initialized_frames_ = 0;
    modes_.fill(TrackMode::Playback);
    playback_levels_.fill(0.0f);
    last_loop_mix_ = 0.0f;
    for(size_t track = 0; track < config::kTrackCount; ++track)
    {
        // Empty loops need no monitor fade. The global duck retains its current
        // value and is retargeted after effective recording activity is resolved.
        audition_[track].Reset(1.0f);
        // A held request must be released before it can record after this reset.
        overwrite_inhibited_[track] = controls.overwrite[track];
        overdub_inhibited_[track] = controls.overdub[track];
    }
}

void Engine::BeginBlock(const Controls& controls)
{
    uint32_t requested = length_seconds_;
    const bool both_length_buttons = controls.length_down_held
                                     && controls.length_up_held;
    if(!both_length_buttons
       && controls.length_down_pressed != controls.length_up_pressed)
    {
        if(controls.length_down_pressed && requested > config::kMinLengthSeconds)
            --requested;
        else if(controls.length_up_pressed
                && requested < config::kMaxLengthSeconds)
            ++requested;
    }
    if(requested != length_seconds_)
        ChangeLength(requested, controls);

    recording_ = false;
    for(size_t track = 0; track < config::kTrackCount; ++track)
    {
        if(!controls.overwrite[track])
            overwrite_inhibited_[track] = false;
        if(!controls.overdub[track])
            overdub_inhibited_[track] = false;

        const bool overwrite = controls.overwrite[track]
                               && !overwrite_inhibited_[track];
        const bool overdub = controls.overdub[track]
                             && !overdub_inhibited_[track];
        modes_[track] = overwrite ? TrackMode::Overwrite
                                 : (overdub ? TrackMode::Overdub
                                            : TrackMode::Playback);
        recording_ = recording_ || overwrite || overdub;
        audition_[track].Retarget(overwrite ? 0.0f : 1.0f,
                                 audition_ramp_samples_);

        const float p = Clamp(controls.pots[track], 0.0f, 1.0f);
        const float q = Clamp((p - config::kPotDeadZone)
                                  / (1.0f - config::kPotDeadZone),
                              0.0f,
                              1.0f);
        target_gains_[track] = q * q;
    }
    duck_.Retarget(recording_ ? config::kDuckGain : 1.0f,
                   recording_ ? duck_attack_samples_ : duck_release_samples_);
}

template<bool FreshFrame>
float Engine::ProcessTracks(float* frame, float captured)
{
    float loop_mix = 0.0f;
    for(size_t track = 0; track < config::kTrackCount; ++track)
    {
        // Uninitialized storage is logically silent. Fuse initialization with
        // the transaction so every fresh sample receives exactly one final write.
        const float old = FreshFrame ? 0.0f : frame[track];
        if(modes_[track] == TrackMode::Overwrite)
            frame[track] = captured;
        else if(modes_[track] == TrackMode::Overdub)
            frame[track] = old + captured;
        else if(FreshFrame)
            frame[track] = 0.0f;

        gains_[track] += pot_step_ * (target_gains_[track] - gains_[track]);
        if(target_gains_[track] == 0.0f
           && gains_[track] < config::kPotMuteThreshold)
            gains_[track] = 0.0f;
        else if(target_gains_[track] == 1.0f
                && 1.0f - gains_[track] < config::kPotUnityThreshold)
            gains_[track] = 1.0f;

        // Reading old before writing is deliberate: the captured input remains
        // audible exactly once via its direct monitor, even during overdubbing.
        const float monitored = audition_[track].Next() * old;
        loop_mix += gains_[track] * monitored;

        // Show actual track playback before its volume pot or output gains.
        // Freshly captured input is excluded by the same monitoring policy as
        // the audio mix; the envelope only smooths the visual indication.
        const float peak = std::fabs(monitored);
        const float released = playback_levels_[track] * playback_led_decay_;
        playback_levels_[track] = peak > released ? peak : released;
        if(playback_levels_[track] < config::kPlaybackLedSilenceThreshold)
            playback_levels_[track] = 0.0f;
    }

    return loop_mix;
}

float Engine::Process(float recording_input, float passthrough_input)
{
    float* frame = samples_ + static_cast<size_t>(position_) * config::kTrackCount;
    const bool fresh_frame = position_ >= initialized_frames_;

    const float captured = config::kRecordingGain * recording_input;
    const float loop_mix = fresh_frame ? ProcessTracks<true>(frame, captured)
                                       : ProcessTracks<false>(frame, captured);

    // Publish validity only after all eight final sample values are installed.
    if(fresh_frame)
        initialized_frames_ = position_ + 1;

    last_loop_mix_ = loop_mix;
    const float mix = config::kRecordMonitorGain * recording_input
                      + config::kPassthroughGain * passthrough_input + loop_mix;
    const float scaled = config::kMasterGain * mix;
    if(scaled < -1.0f || scaled > 1.0f)
        clip_remaining_ = clip_hold_samples_;
    else if(clip_remaining_ != 0)
        --clip_remaining_;

    const float output = duck_.Next() * Clamp(scaled, -1.0f, 1.0f);
    if(++position_ == length_frames_)
        position_ = 0;
    return output;
}

EngineState Engine::GetState() const
{
    EngineState result;
    result.position = position_;
    result.length_frames = length_frames_;
    result.initialized_frames = initialized_frames_;
    result.length_seconds = length_seconds_;
    result.modes = modes_;
    result.playback_levels = playback_levels_;
    result.clipped = clip_remaining_ != 0;
    result.recording = recording_;
    result.duck_gain = duck_.value;
    return result;
}

float Engine::ReadSample(uint32_t frame, size_t track) const
{
    if(track >= config::kTrackCount || frame >= length_frames_
       || frame >= initialized_frames_)
        return 0.0f;
    return samples_[static_cast<size_t>(frame) * config::kTrackCount + track];
}
} // namespace looper
