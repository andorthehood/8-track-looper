#include "config.h"
#include "engine.h"
#include "gate_recorder.h"
#include "led_profile.h"
#include "level_meter.h"
#include "recording_key.h"
#include "ui_mailbox.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <iostream>
#include <limits>
#include <sstream>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

namespace
{
using looper::Controls;
using looper::Engine;
using looper::EngineSettings;
using looper::TrackMode;
namespace config = looper::config;

void Check(bool condition, const char* expression, int line)
{
    if(!condition)
    {
        std::ostringstream message;
        message << "line " << line << ": " << expression;
        throw std::runtime_error(message.str());
    }
}

void Near(float actual, float expected, float tolerance, int line)
{
    if(!std::isfinite(actual) || std::fabs(actual - expected) > tolerance)
    {
        std::ostringstream message;
        message << "line " << line << ": expected " << expected << ", got "
                << actual << " (tolerance " << tolerance << ')';
        throw std::runtime_error(message.str());
    }
}

#define CHECK(expression) Check((expression), #expression, __LINE__)
#define NEAR(actual, expected, tolerance) Near((actual), (expected), (tolerance), __LINE__)

EngineSettings Settings(uint32_t sample_rate, uint32_t seconds)
{
    EngineSettings settings;
    settings.sample_rate = sample_rate;
    settings.initial_length_seconds = seconds;
    return settings;
}

struct Fixture
{
    static constexpr uint32_t kSampleRate = 1000;
    static constexpr float kStale = 17.25f;

    std::vector<float> memory;
    Engine engine;
    Controls controls{};

    explicit Fixture(uint32_t seconds = 1)
        : memory(static_cast<size_t>(kSampleRate) * config::kMaxLengthSeconds
                     * config::kTrackCount,
                 kStale),
          engine(memory.data(), kSampleRate * config::kMaxLengthSeconds,
                 Settings(kSampleRate, seconds))
    {
    }

    void Apply() { engine.BeginBlock(controls); }
    void Arm() { Apply(); }
    float Process(float left = 0.0f, float right = 0.0f)
    {
        return engine.Process(left, right);
    }
    float Run(uint32_t count, float left = 0.0f, float right = 0.0f)
    {
        float output = 0.0f;
        for(uint32_t i = 0; i < count; ++i)
            output = Process(left, right);
        return output;
    }
    float& Raw(uint32_t frame, size_t track)
    {
        return memory[static_cast<size_t>(frame) * config::kTrackCount + track];
    }
    void Prime(size_t track, float value)
    {
        Arm();
        Run(engine.GetState().length_frames);
        for(uint32_t frame = 0; frame < engine.GetState().length_frames; ++frame)
            Raw(frame, track) = value;
    }
};

constexpr uint32_t Fixture::kSampleRate;
constexpr float Fixture::kStale;

// Reproduce the SDK's 1 kHz eight-bit history and its paired debounced edges.
// A raw one means released; zero means pressed. History begins at zero on boot.
struct RecordingKeyTrace
{
    looper::RecordingKey key;
    uint8_t history = 0;
    unsigned press_transitions = 0;
    unsigned release_transitions = 0;

    void Scan(bool raw_released)
    {
        history = static_cast<uint8_t>((static_cast<unsigned>(history) << 1)
                                       | (raw_released ? 1U : 0U));
        const bool was_held = key.Held();
        key.Update(history == 0x80, history == 0x7f);
        press_transitions += !was_held && key.Held() ? 1U : 0U;
        release_transitions += was_held && !key.Held() ? 1U : 0U;
    }

    void Repeat(bool raw_released, unsigned count)
    {
        for(unsigned scan = 0; scan < count; ++scan)
            Scan(raw_released);
    }
};

void ScanRecordingKey(Fixture& fixture, RecordingKeyTrace& key,
                      bool raw_released, float input = 0.25f)
{
    key.Scan(raw_released);
    fixture.controls.overwrite[0] = key.key.Held();
    fixture.Apply();
    fixture.Process(input);
}

void ScanRecordingKey(Fixture& fixture, RecordingKeyTrace& key,
                      bool raw_released, unsigned count, float input)
{
    for(unsigned scan = 0; scan < count; ++scan)
        ScanRecordingKey(fixture, key, raw_released, input);
}

void RecordingKeyRequiresAFullBootRelease()
{
    RecordingKeyTrace trace;
    CHECK(trace.key.Held());
    trace.Repeat(false, 10);
    trace.Scan(true); // A one-millisecond release glitch cannot arm the key.
    for(unsigned scan = 0; scan < 8; ++scan)
    {
        trace.Scan(false);
        CHECK(trace.key.Held());
    }
    CHECK(trace.release_transitions == 0);
    for(unsigned scan = 0; scan < 6; ++scan)
    {
        trace.Scan(true);
        CHECK(trace.key.Held());
    }
    trace.Scan(true);
    CHECK(!trace.key.Held());
    CHECK(trace.release_transitions == 1);
    trace.Repeat(true, 20);
    CHECK(!trace.key.Held());
    CHECK(trace.release_transitions == 1);
}

void RecordingKeyIgnoresReleaseGlitchesWhileHeld()
{
    RecordingKeyTrace trace;
    trace.Repeat(true, 8);
    trace.Repeat(false, 8);
    CHECK(trace.key.Held());
    CHECK(trace.press_transitions == 1);
    trace.Scan(true);
    CHECK(trace.history != 0); // KeyboardState()==0x00 would now drop the hold.
    CHECK(trace.key.Held());
    for(unsigned scan = 0; scan < 8; ++scan)
    {
        trace.Scan(false);
        CHECK(trace.key.Held());
    }
    CHECK(trace.press_transitions == 1);
    CHECK(trace.release_transitions == 1); // Only the original boot release.
    trace.Repeat(true, 6);
    CHECK(trace.key.Held());
    trace.Scan(true);
    CHECK(!trace.key.Held());
    CHECK(trace.release_transitions == 2);
    trace.Repeat(true, 4);
    CHECK(trace.release_transitions == 2);
    trace.Repeat(false, 6);
    CHECK(!trace.key.Held());
    trace.Scan(false);
    CHECK(trace.key.Held());
    CHECK(trace.press_transitions == 2);
}

void RecordingKeyRejectsShortPresses()
{
    for(unsigned pressed_scans = 1; pressed_scans < 7; ++pressed_scans)
    {
        RecordingKeyTrace trace;
        trace.Repeat(true, 8);
        trace.Repeat(false, pressed_scans);
        CHECK(!trace.key.Held());
        trace.Repeat(true, 8);
        CHECK(!trace.key.Held());
        CHECK(trace.press_transitions == 0);
        trace.Repeat(false, 7);
        CHECK(trace.key.Held());
        CHECK(trace.press_transitions == 1);
    }
}

void RecordingCaptureSurvivesBounceAndEndsAtDebouncedRelease()
{
    Fixture f;
    RecordingKeyTrace key;
    ScanRecordingKey(f, key, true, 8, 0.25f); // Released and armed at startup.
    ScanRecordingKey(f, key, false, 8, 0.25f); // Capture starts at frame 14.
    ScanRecordingKey(f, key, false, 5, 0.25f);
    ScanRecordingKey(f, key, true, 1, 0.25f); // One raw release bounce.
    ScanRecordingKey(f, key, false, 8, 0.25f);
    ScanRecordingKey(f, key, true, 7, 0.25f); // Genuine release at frame 36.
    ScanRecordingKey(f, key, true, 3, 0.25f);
    CHECK(f.engine.GetState().position == 40);
    CHECK(f.engine.GetState().modes[0] == TrackMode::Playback);
    for(uint32_t frame = 0; frame < 40; ++frame)
        NEAR(f.engine.ReadSample(frame, 0),
             frame >= 14 && frame < 36 ? 0.25f : 0.0f, 1e-7f);
    ScanRecordingKey(f, key, false, 7, 0.5f);
    CHECK(f.engine.GetState().modes[0] == TrackMode::Overwrite);
    for(uint32_t frame = 40; frame < 46; ++frame)
        NEAR(f.engine.ReadSample(frame, 0), 0.0f, 0.0f);
    NEAR(f.engine.ReadSample(46, 0), 0.5f, 1e-7f);
}

void RecordingBounceCannotBypassBootOrResetInhibition()
{
    Fixture f(2);
    RecordingKeyTrace key;
    ScanRecordingKey(f, key, false, 10, 0.5f);
    ScanRecordingKey(f, key, true, 1, 0.5f);
    ScanRecordingKey(f, key, false, 8, 0.5f);
    CHECK(!f.engine.GetState().recording);
    for(uint32_t frame = 0; frame < 19; ++frame)
        NEAR(f.engine.ReadSample(frame, 0), 0.0f, 0.0f);
    ScanRecordingKey(f, key, true, 8, 0.5f);
    ScanRecordingKey(f, key, false, 7, 0.5f);
    CHECK(f.engine.GetState().modes[0] == TrackMode::Overwrite);

    f.controls.length_down_held = true;
    f.controls.length_down_pressed = true;
    ScanRecordingKey(f, key, false, 0.5f);
    CHECK(f.engine.GetState().length_seconds == 1);
    CHECK(!f.engine.GetState().recording);
    f.controls.length_down_held = false;
    f.controls.length_down_pressed = false;
    ScanRecordingKey(f, key, true, 1, 0.5f);
    ScanRecordingKey(f, key, false, 8, 0.5f);
    CHECK(!f.engine.GetState().recording);
    for(uint32_t frame = 0; frame < 10; ++frame)
        NEAR(f.engine.ReadSample(frame, 0), 0.0f, 0.0f);
    ScanRecordingKey(f, key, true, 8, 0.5f);
    ScanRecordingKey(f, key, false, 6, 0.5f);
    CHECK(!f.engine.GetState().recording);
    const uint32_t fresh_frame = f.engine.GetState().position;
    ScanRecordingKey(f, key, false, 0.5f);
    CHECK(f.engine.GetState().modes[0] == TrackMode::Overwrite);
    NEAR(f.engine.ReadSample(fresh_frame, 0), 0.5f, 1e-7f);
}

void RepeatGate(looper::GateRecorder& gate, bool high, unsigned scans)
{
    for(unsigned scan = 0; scan < scans; ++scan)
        gate.UpdateGate(high);
}

void CheckGateHolds(const Controls& controls, bool valid, size_t selected_track = 0,
                    TrackMode mode = TrackMode::Playback)
{
    for(size_t track = 0; track < config::kTrackCount; ++track)
    {
        CHECK(controls.overwrite[track]
              == (valid && track == selected_track && mode == TrackMode::Overwrite));
        CHECK(controls.overdub[track]
              == (valid && track == selected_track && mode == TrackMode::Overdub));
    }
}

void GateRequiresAStableLowBeforeItsFirstRecordingRise()
{
    looper::GateRecorder gate;
    Controls controls;
    CHECK(gate.GateHeld());
    CHECK(gate.WaitingForLow());
    CHECK(!gate.Armed().valid);
    CHECK(!gate.Active().valid);
    gate.Select(2, TrackMode::Overwrite);
    CHECK(gate.Armed().valid);
    CHECK(gate.Armed().track == 2);
    CHECK(gate.Armed().mode == TrackMode::Overwrite);
    RepeatGate(gate, true, 30);
    gate.Apply(controls);
    CheckGateHolds(controls, false);
    CHECK(gate.WaitingForLow());
    RepeatGate(gate, false, 6);
    CHECK(gate.GateHeld());
    CHECK(gate.WaitingForLow());
    gate.UpdateGate(false);
    CHECK(!gate.GateHeld());
    CHECK(!gate.WaitingForLow());
    gate.Apply(controls);
    CheckGateHolds(controls, false);
    RepeatGate(gate, true, 6);
    CHECK(!gate.GateHeld());
    CHECK(!gate.Active().valid);
    gate.UpdateGate(true);
    CHECK(gate.GateHeld());
    CHECK(gate.Active().valid);
    gate.Apply(controls);
    CheckGateHolds(controls, true, 2, TrackMode::Overwrite);
}

void GateRejectsShortPulsesAndRetainsHoldsAcrossLowGlitches()
{
    looper::GateRecorder gate;
    Controls controls;
    gate.Select(1, TrackMode::Overdub);
    RepeatGate(gate, false, 7);
    RepeatGate(gate, true, 6);
    RepeatGate(gate, false, 7);
    CHECK(!gate.GateHeld());
    CHECK(!gate.Active().valid);
    gate.Apply(controls);
    CheckGateHolds(controls, false);
    RepeatGate(gate, true, 7);
    CHECK(gate.GateHeld());
    gate.UpdateGate(false);
    CHECK(gate.GateHeld());
    RepeatGate(gate, true, 8);
    gate.Apply(controls);
    CheckGateHolds(controls, true, 1, TrackMode::Overdub);
    RepeatGate(gate, false, 6);
    CHECK(gate.GateHeld());
    CHECK(gate.Active().valid);
    gate.UpdateGate(false);
    CHECK(!gate.GateHeld());
    CHECK(!gate.Active().valid);
    gate.Apply(controls);
    CheckGateHolds(controls, false);
}

void GateSelectionIsLatchedAtTheRecognizedRisingEdge()
{
    looper::GateRecorder gate;
    RepeatGate(gate, false, 7);
    gate.Select(1, TrackMode::Overwrite);
    CHECK(!gate.Active().valid); // Selection alone never starts a capture.
    RepeatGate(gate, true, 6);
    gate.Select(5, TrackMode::Overdub); // The key scan precedes this block's edge.
    gate.UpdateGate(true);
    CHECK(gate.Active().track == 5);
    CHECK(gate.Active().mode == TrackMode::Overdub);
    gate.Select(3, TrackMode::Overwrite);
    RepeatGate(gate, true, 20);
    CHECK(gate.Armed().track == 3);
    CHECK(gate.Armed().mode == TrackMode::Overwrite);
    CHECK(gate.Active().track == 5);
    CHECK(gate.Active().mode == TrackMode::Overdub);
    RepeatGate(gate, false, 7);
    RepeatGate(gate, true, 7);
    CHECK(gate.Active().track == 3);
    CHECK(gate.Active().mode == TrackMode::Overwrite);
    gate.Select(3, TrackMode::Overdub);
    CHECK(gate.Active().mode == TrackMode::Overwrite);
    RepeatGate(gate, false, 7);
    RepeatGate(gate, true, 7);
    CHECK(gate.Active().track == 3);
    CHECK(gate.Active().mode == TrackMode::Overdub);
}

void GateIgnoresInvalidSelectionsAndPreservesNonRecordingControls()
{
    looper::GateRecorder gate;
    Controls controls;
    controls.overwrite.fill(true);
    controls.overdub.fill(true);
    controls.pots[6] = 0.9f;
    controls.length_up_held = true;
    controls.length_up_pressed = true;
    RepeatGate(gate, false, 7);
    RepeatGate(gate, true, 7); // No selection was armed on this valid gate rise.
    gate.Apply(controls);
    CheckGateHolds(controls, false);
    CHECK(controls.pots[6] == 0.9f);
    CHECK(controls.length_up_held);
    CHECK(controls.length_up_pressed);
    gate.Select(2, TrackMode::Overwrite);
    CHECK(!gate.Active().valid); // Selecting while already high is queued too.
    gate.Select(config::kTrackCount, TrackMode::Overdub);
    gate.Select(std::numeric_limits<size_t>::max(), TrackMode::Overwrite);
    gate.Select(0, TrackMode::Playback);
    gate.Select(0, static_cast<TrackMode>(99));
    CHECK(gate.Armed().valid);
    CHECK(gate.Armed().track == 2);
    CHECK(gate.Armed().mode == TrackMode::Overwrite);
    RepeatGate(gate, false, 7);
    RepeatGate(gate, true, 7);
    controls.overwrite.fill(true);
    controls.overdub.fill(true);
    gate.Apply(controls);
    CheckGateHolds(controls, true, 2, TrackMode::Overwrite);
    CHECK(controls.pots[6] == 0.9f);
    CHECK(controls.length_up_held);
    CHECK(controls.length_up_pressed);
}

void ScanGateEngine(Fixture& fixture, looper::GateRecorder& gate, bool high,
                    unsigned scans, float left = 0.1f, float right = 0.8f)
{
    for(unsigned scan = 0; scan < scans; ++scan)
    {
        gate.UpdateGate(high);
        gate.Apply(fixture.controls);
        fixture.Apply();
        fixture.Process(left, right);
    }
}

void GateCapturesOnlyTheSelectedTrackAtFullRecordingGain()
{
    Fixture f;
    f.Prime(3, 0.2f);
    looper::GateRecorder gate;
    gate.Select(3, TrackMode::Overwrite);
    ScanGateEngine(f, gate, false, 7);
    ScanGateEngine(f, gate, true, 7);
    ScanGateEngine(f, gate, true, 10);
    ScanGateEngine(f, gate, false, 7);
    CHECK(f.engine.GetState().position == 31);
    CHECK(!f.engine.GetState().recording);
    gate.Select(3, TrackMode::Overdub);
    ScanGateEngine(f, gate, true, 7);
    ScanGateEngine(f, gate, true, 3);
    ScanGateEngine(f, gate, false, 7);
    CHECK(f.engine.GetState().position == 48);
    for(uint32_t frame = 0; frame < 48; ++frame)
    {
        const float expected = frame >= 13 && frame < 30 ? 0.1f
            : (frame >= 37 && frame < 47 ? 0.3f : 0.2f);
        NEAR(f.engine.ReadSample(frame, 3), expected, 1e-6f);
        for(size_t track = 0; track < config::kTrackCount; ++track)
            if(track != 3)
                NEAR(f.engine.ReadSample(frame, track), 0.0f, 0.0f);
    }
    CHECK(f.controls.pots[3] == 0.0f);
}

void QueuedGateSelectionCannotBypassLengthResetInhibition()
{
    Fixture f(2);
    looper::GateRecorder gate;
    gate.Select(0, TrackMode::Overwrite);
    ScanGateEngine(f, gate, false, 7);
    ScanGateEngine(f, gate, true, 10);
    CHECK(f.engine.GetState().modes[0] == TrackMode::Overwrite);
    f.controls.length_down_held = true;
    f.controls.length_down_pressed = true;
    ScanGateEngine(f, gate, true, 1, 0.25f, 0.75f);
    CHECK(f.engine.GetState().length_seconds == 1);
    CHECK(!f.engine.GetState().recording);
    f.controls.length_down_held = false;
    f.controls.length_down_pressed = false;
    gate.Select(1, TrackMode::Overdub);
    ScanGateEngine(f, gate, true, 20, 0.25f, 0.75f);
    CHECK(gate.Active().track == 0);
    CHECK(gate.Armed().track == 1);
    CHECK(!f.engine.GetState().recording);
    for(uint32_t frame = 0; frame < 21; ++frame)
        for(size_t track = 0; track < config::kTrackCount; ++track)
            NEAR(f.engine.ReadSample(frame, track), 0.0f, 0.0f);
    ScanGateEngine(f, gate, false, 6, 0.25f, 0.75f);
    CHECK(!f.engine.GetState().recording);
    ScanGateEngine(f, gate, false, 1, 0.25f, 0.75f);
    CHECK(!gate.GateHeld());
    ScanGateEngine(f, gate, true, 6, 0.25f, 0.75f);
    CHECK(!f.engine.GetState().recording);
    const uint32_t fresh_frame = f.engine.GetState().position;
    ScanGateEngine(f, gate, true, 1, 0.25f, 0.75f);
    CHECK(f.engine.GetState().modes[0] == TrackMode::Playback);
    CHECK(f.engine.GetState().modes[1] == TrackMode::Overdub);
    NEAR(f.engine.ReadSample(fresh_frame, 0), 0.0f, 0.0f);
    NEAR(f.engine.ReadSample(fresh_frame, 1), 0.25f, 1e-7f);
}

void StartupIsLogicalAndBounded()
{
    Fixture f;
    CHECK(std::all_of(f.memory.begin(), f.memory.end(),
                      [](float value) { return value == Fixture::kStale; }));
    CHECK(f.engine.GetState().position == 0);
    CHECK(f.engine.GetState().initialized_frames == 0);
    NEAR(f.engine.ReadSample(0, 0), 0.0f, 0.0f);
    NEAR(f.engine.ReadSample(900, 7), 0.0f, 0.0f);
    f.Arm();
    NEAR(f.Process(0.1f, 0.2f), 0.15f, 1e-6f);
    CHECK(f.engine.GetState().initialized_frames == 1);
    for(size_t track = 0; track < config::kTrackCount; ++track)
        NEAR(f.Raw(0, track), 0.0f, 0.0f);
    CHECK(f.Raw(1, 0) == Fixture::kStale);
    NEAR(f.engine.ReadSample(1, 0), 0.0f, 0.0f);
    NEAR(f.engine.ReadSample(0, 8), 0.0f, 0.0f);
    NEAR(f.engine.ReadSample(1000, 0), 0.0f, 0.0f);
}

void BootKeysRequireIndependentRelease()
{
    Fixture f;
    f.controls.overwrite[0] = true;
    f.controls.overdub[1] = true;
    f.Apply();
    f.Run(20, 0.4f);
    CHECK(!f.engine.GetState().recording);
    NEAR(f.engine.ReadSample(0, 0), 0.0f, 0.0f);
    NEAR(f.engine.ReadSample(0, 1), 0.0f, 0.0f);
    f.controls.overwrite[0] = false;
    f.Apply();
    f.controls.overwrite[0] = true;
    f.Apply();
    CHECK(f.engine.GetState().modes[0] == TrackMode::Overwrite);
    CHECK(f.engine.GetState().modes[1] == TrackMode::Playback);
    f.Process(0.4f);
    NEAR(f.engine.ReadSample(20, 0), 0.4f, 1e-7f);
    NEAR(f.engine.ReadSample(20, 1), 0.0f, 0.0f);
}

void TimelineContinuesWhenSilentAndMuted()
{
    Fixture f(2);
    f.Arm();
    f.Run(2007);
    CHECK(f.engine.GetState().position == 7);
    CHECK(f.engine.GetState().length_frames == 2000);
    CHECK(f.engine.GetState().initialized_frames == 2000);
    f.Apply();
    CHECK(f.engine.GetState().position == 7);
}

void PartialOverwriteAndReleaseHaveNoCaptureTail()
{
    Fixture f;
    f.Arm();
    f.Run(100);
    f.controls.overwrite[2] = true;
    f.Apply();
    f.Run(7, 0.2f, 0.8f);
    CHECK(f.engine.GetState().position == 107);
    for(uint32_t frame = 100; frame < 107; ++frame)
    {
        NEAR(f.engine.ReadSample(frame, 2), 0.2f, 1e-7f);
        for(size_t track = 0; track < config::kTrackCount; ++track)
            if(track != 2)
                NEAR(f.engine.ReadSample(frame, track), 0.0f, 0.0f);
    }
    f.controls.overwrite[2] = false;
    f.Apply();
    f.Run(3, 0.9f);
    for(uint32_t frame = 107; frame < 110; ++frame)
        NEAR(f.engine.ReadSample(frame, 2), 0.0f, 0.0f);
    NEAR(f.engine.ReadSample(99, 2), 0.0f, 0.0f);
    CHECK(f.engine.GetState().position == 110);
}

void OverdubAddsAcrossLapsWithoutNormalizing()
{
    Fixture f;
    f.Prime(0, 0.2f);
    f.controls.overdub[0] = true;
    f.Apply();
    f.Process(0.1f, 0.8f);
    NEAR(f.engine.ReadSample(0, 0), 0.3f, 1e-6f);
    f.Run(999, 0.1f, 0.8f);
    CHECK(f.engine.GetState().position == 0);
    f.Process(0.1f, 0.8f);
    NEAR(f.engine.ReadSample(0, 0), 0.4f, 1e-6f);
    NEAR(f.engine.GetState().duck_gain, config::kDuckGain, 1e-6f);
    CHECK(f.engine.GetState().modes[0] == TrackMode::Overdub);
}

void InternalStorageCanExceedOutputRange()
{
    Fixture f;
    f.Prime(0, 0.95f);
    f.Raw(0, 1) = -2.0f;
    f.controls.overdub[0] = true;
    f.controls.overdub[1] = true;
    f.Apply();
    f.Process(0.55f);
    NEAR(f.engine.ReadSample(0, 0), 1.5f, 1e-6f);
    NEAR(f.engine.ReadSample(0, 1), -1.45f, 1e-6f);
}

void OverwriteReplacesAcrossMultipleLaps()
{
    Fixture f;
    f.Arm();
    f.controls.overwrite[0] = true;
    f.Apply();
    f.Run(1000, 0.2f);
    f.Run(1000, 0.3f);
    CHECK(f.engine.GetState().position == 0);
    for(uint32_t frame = 0; frame < 1000; ++frame)
        NEAR(f.engine.ReadSample(frame, 0), 0.3f, 1e-6f);
    NEAR(f.engine.GetState().duck_gain, config::kDuckGain, 1e-6f);
}

void MixedModesAndSameTrackPriority()
{
    Fixture f;
    f.Prime(0, 0.2f);
    for(uint32_t frame = 0; frame < 1000; ++frame)
        f.Raw(frame, 1) = 0.5f;
    f.controls.overwrite[0] = true;
    f.controls.overdub[0] = true;
    f.controls.overdub[1] = true;
    f.Apply();
    CHECK(f.engine.GetState().modes[0] == TrackMode::Overwrite);
    CHECK(f.engine.GetState().modes[1] == TrackMode::Overdub);
    f.Process(0.1f);
    NEAR(f.engine.ReadSample(0, 0), 0.1f, 1e-6f);
    NEAR(f.engine.ReadSample(0, 1), 0.6f, 1e-6f);
    f.controls.overwrite[0] = false;
    f.Apply();
    CHECK(f.engine.GetState().modes[0] == TrackMode::Overdub);
    CHECK(f.engine.GetState().position == 1);
    f.Process(0.1f);
    NEAR(f.engine.ReadSample(1, 0), 0.3f, 1e-6f);
    f.controls.overwrite[0] = true;
    f.controls.overdub[0] = false;
    f.Apply();
    CHECK(f.engine.GetState().modes[0] == TrackMode::Overwrite);
}

void OverdubMonitorUsesOldSampleAndOneDirectPath()
{
    Fixture f;
    f.Prime(0, 0.2f);
    f.controls.pots[0] = 1.0f;
    f.Apply();
    f.Run(100);
    f.controls.overdub[0] = true;
    f.Apply();
    const float output = f.Run(8, 0.1f, 0.05f);
    const float expected = config::kMasterGain * (0.2f + 0.1f + 0.05f)
                           * config::kDuckGain;
    NEAR(output, expected, 2e-6f);
    NEAR(f.engine.ReadSample(107, 0), 0.3f, 1e-6f);
}

void OverwriteMonitorRampsIndependentlyOfCapture()
{
    Fixture f;
    f.Prime(0, 0.4f);
    f.controls.pots[0] = 1.0f;
    f.Apply();
    f.Run(100);
    f.controls.overwrite[0] = true;
    f.Apply();
    const float first = f.Process(0.1f, 0.05f);
    NEAR(f.engine.LoopMix(), 0.8f * 0.4f, 1e-6f);
    NEAR(first / f.engine.GetState().duck_gain,
         config::kMasterGain * (0.1f + 0.05f + 0.8f * 0.4f), 2e-6f);
    const float settled = f.Run(4, 0.1f, 0.05f);
    NEAR(f.engine.LoopMix(), 0.0f, 0.0f);
    NEAR(settled, config::kMasterGain * 0.15f * config::kDuckGain, 2e-6f);
    f.controls.overwrite[0] = false;
    f.Apply();
    const float released = f.Process(0.1f, 0.05f);
    NEAR(f.engine.LoopMix(), 0.2f * 0.4f, 1e-6f);
    NEAR(released / f.engine.GetState().duck_gain,
         config::kMasterGain * (0.15f + 0.2f * 0.4f), 2e-6f);
    NEAR(f.engine.ReadSample(105, 0), 0.4f, 1e-6f);
    const float recovered = f.Run(4, 0.1f, 0.05f);
    NEAR(f.engine.LoopMix(), 0.4f, 1e-6f);
    NEAR(recovered / f.engine.GetState().duck_gain,
         config::kMasterGain * 0.55f, 2e-6f);
}

void PotTaperHasExactMuteAndUnityEndpoints()
{
    Fixture f;
    f.Prime(0, 0.8f);
    f.controls.pots[0] = 0.005f;
    f.Apply();
    CHECK(f.Run(200) == 0.0f);
    f.controls.pots[0] = 1.0f;
    f.Apply();
    NEAR(f.Run(120), 0.4f, 1e-7f);
    f.controls.pots[0] = 0.5025f;
    f.Apply();
    NEAR(f.Run(200), 0.1f, 1e-6f);
    f.controls.pots[0] = 0.0f;
    f.Apply();
    CHECK(f.Run(200) == 0.0f);
    NEAR(f.engine.ReadSample(0, 0), 0.8f, 1e-7f);
}

void StorageIgnoresPlaybackVolumeAndDucking()
{
    Fixture a;
    Fixture b;
    a.Arm();
    b.Arm();
    b.controls.overdub[7] = true;
    b.Apply();
    a.Run(100);
    b.Run(100);
    a.controls.overwrite[0] = true;
    b.controls.overwrite[0] = true;
    b.controls.pots[0] = 1.0f;
    a.Apply();
    b.Apply();
    a.Process(0.25f, 0.9f);
    b.Process(0.25f, 0.9f);
    CHECK(a.engine.GetState().duck_gain > b.engine.GetState().duck_gain);
    a.Run(9, 0.25f, 0.9f);
    b.Run(9, 0.25f, 0.9f);
    for(uint32_t frame = 100; frame < 110; ++frame)
    {
        NEAR(a.engine.ReadSample(frame, 0), 0.25f, 1e-7f);
        NEAR(b.engine.ReadSample(frame, 0), 0.25f, 1e-7f);
    }
}

void GlobalDuckHasOneTargetAndLinearRetargeting()
{
    Fixture f;
    f.Arm();
    NEAR(f.Process(0.1f, 0.2f), 0.15f, 1e-7f);
    f.controls.overdub[0] = true;
    f.Apply();
    f.Run(2, 0.1f, 0.2f);
    const float partial = 1.0f + 2.0f * (config::kDuckGain - 1.0f) / 5.0f;
    NEAR(f.engine.GetState().duck_gain, partial, 1e-6f);
    f.controls.overdub[0] = false;
    f.Apply();
    NEAR(f.engine.GetState().duck_gain, partial, 1e-6f);
    f.Process(0.1f, 0.2f);
    NEAR(f.engine.GetState().duck_gain, partial + (1.0f - partial) / 100.0f,
         1e-6f);
    f.Run(99, 0.1f, 0.2f);
    NEAR(f.engine.GetState().duck_gain, 1.0f, 0.0f);
    f.controls.overdub.fill(true);
    f.Apply();
    NEAR(f.Run(5, 0.1f, 0.2f), 0.15f * config::kDuckGain, 1e-6f);
    f.controls.overdub[0] = false;
    f.Apply();
    f.Run(120);
    NEAR(f.engine.GetState().duck_gain, config::kDuckGain, 1e-7f);
    f.controls.overdub.fill(false);
    f.Apply();
    f.Run(100);
    NEAR(f.engine.GetState().duck_gain, 1.0f, 0.0f);
}

void OutputProtectionPrecedesDuckingAndHoldsClipStatus()
{
    Fixture f;
    f.Arm();
    f.controls.overdub[0] = true;
    f.Apply();
    f.Run(5);
    NEAR(f.Process(4.0f, 4.0f), config::kDuckGain, 1e-7f);
    CHECK(f.engine.GetState().clipped);
    NEAR(f.Process(-4.0f, -4.0f), -config::kDuckGain, 1e-7f);
    CHECK(f.engine.ReadSample(5, 0) == 4.0f);
    CHECK(f.engine.ReadSample(6, 0) == -4.0f);
    f.Run(400);
    CHECK(f.engine.GetState().clipped);
    f.Run(102);
    CHECK(!f.engine.GetState().clipped);
}

void LengthResetClearsLogicallyAndInhibitsHeldKeys()
{
    Fixture f(2);
    f.Prime(0, 0.7f);
    f.controls.overdub[0] = true;
    f.Apply();
    f.Run(10, 0.1f);
    const float previous_duck = f.engine.GetState().duck_gain;
    f.controls.length_down_held = true;
    f.controls.length_down_pressed = true;
    f.Apply();
    auto state = f.engine.GetState();
    CHECK(state.length_seconds == 1);
    CHECK(state.length_frames == 1000);
    CHECK(state.position == 0);
    CHECK(state.initialized_frames == 0);
    CHECK(!state.recording);
    NEAR(state.duck_gain, previous_duck, 0.0f);
    NEAR(f.engine.ReadSample(0, 0), 0.0f, 0.0f);
    const float output = f.Process(0.1f, 0.2f);
    NEAR(output / f.engine.GetState().duck_gain, 0.15f, 1e-6f);
    NEAR(f.engine.ReadSample(0, 0), 0.0f, 0.0f);
    f.controls.length_down_pressed = false;
    f.controls.length_down_held = false;
    f.controls.overwrite[1] = true;
    f.Apply();
    CHECK(f.engine.GetState().modes[0] == TrackMode::Playback);
    CHECK(f.engine.GetState().modes[1] == TrackMode::Overwrite);
    f.Run(10, 0.25f);
    f.controls.overwrite[1] = false;
    f.Apply();
    f.Run(990);
    CHECK(f.engine.GetState().position == 1);
    for(uint32_t frame = 1; frame < 11; ++frame)
        NEAR(f.engine.ReadSample(frame, 1), 0.25f, 1e-7f);
    f.controls.overdub[0] = false;
    f.Apply();
    f.controls.overdub[0] = true;
    f.Apply();
    CHECK(f.engine.GetState().modes[0] == TrackMode::Overdub);
    f.Process(0.1f);
    NEAR(f.engine.ReadSample(1, 0), 0.1f, 1e-7f);
}

void ResetInhibitionIsPerKeyRatherThanPerTrack()
{
    Fixture f(2);
    f.Arm();
    f.controls.overwrite[0] = true;
    f.Apply();
    f.Process(0.2f);
    f.controls.length_down_held = true;
    f.controls.length_down_pressed = true;
    f.Apply();
    f.controls.length_down_pressed = false;
    f.controls.length_down_held = false;
    f.controls.overdub[0] = true;
    f.Apply();
    CHECK(f.engine.GetState().modes[0] == TrackMode::Overdub);
    f.Process(0.1f);
    NEAR(f.engine.ReadSample(0, 0), 0.1f, 1e-7f);
}

void ShrinkAndExpandNeverResurrectStaleSamples()
{
    Fixture f(2);
    f.Prime(0, 0.5f);
    f.controls.length_down_held = true;
    f.controls.length_down_pressed = true;
    f.Apply();
    f.controls.length_down_held = false;
    f.controls.length_down_pressed = false;
    f.controls.overwrite[0] = true;
    f.Apply();
    f.Process(0.2f);
    f.controls.overwrite[0] = false;
    f.Apply();
    f.Run(999);
    NEAR(f.engine.ReadSample(0, 0), 0.2f, 1e-7f);
    f.controls.length_up_held = true;
    f.controls.length_up_pressed = true;
    f.Apply();
    CHECK(f.engine.GetState().length_seconds == 2);
    NEAR(f.engine.ReadSample(0, 0), 0.0f, 0.0f);
    NEAR(f.engine.ReadSample(1500, 0), 0.0f, 0.0f);
    f.controls.length_up_held = false;
    f.controls.length_up_pressed = false;
    f.controls.overdub[0] = true;
    f.Apply();
    f.Process(0.1f);
    f.controls.overdub[0] = false;
    f.Apply();
    f.Run(2000);
    NEAR(f.engine.ReadSample(0, 0), 0.1f, 1e-7f);
    NEAR(f.engine.ReadSample(1500, 0), 0.0f, 0.0f);
}

void LengthLimitsAndBothButtonsAreCompleteNoOps()
{
    for(uint32_t seconds : {1U, 30U})
    {
        Fixture f(seconds);
        f.Arm();
        f.Run(17);
        f.controls.overwrite[0] = true;
        f.Apply();
        f.Process(0.25f);
        const auto before = f.engine.GetState();
        f.controls.length_down_held = seconds == 1;
        f.controls.length_down_pressed = seconds == 1;
        f.controls.length_up_held = seconds == 30;
        f.controls.length_up_pressed = seconds == 30;
        f.Apply();
        const auto after = f.engine.GetState();
        CHECK(after.position == before.position);
        CHECK(after.initialized_frames == before.initialized_frames);
        CHECK(after.length_seconds == before.length_seconds);
        CHECK(after.modes[0] == TrackMode::Overwrite);
        f.Process(0.5f);
        NEAR(f.engine.ReadSample(18, 0), 0.5f, 1e-7f);
    }
    Fixture f(10);
    f.Arm();
    f.Run(17);
    f.controls.length_down_held = true;
    f.controls.length_up_held = true;
    f.controls.length_down_pressed = true;
    f.controls.length_up_pressed = true;
    f.Apply();
    CHECK(f.engine.GetState().length_seconds == 10);
    CHECK(f.engine.GetState().position == 17);
    CHECK(f.engine.GetState().initialized_frames == 17);
}

void PlaybackActivityIgnoresLiveInputAndFreshCapture()
{
    Fixture f;
    for(float level : f.engine.GetState().playback_levels)
        CHECK(level == 0.0f);
    f.Arm();
    f.Run(37, 0.3f, -0.2f);
    for(float level : f.engine.GetState().playback_levels)
        CHECK(level == 0.0f);

    // On the first lap, overdubbing writes a fresh sample while its monitored
    // loop contribution remains the previously empty storage.
    f.controls.overdub[2] = true;
    f.Apply();
    f.Run(963, 0.5f, 0.9f);
    CHECK(f.engine.GetState().position == 0);
    for(float level : f.engine.GetState().playback_levels)
        CHECK(level == 0.0f);
    f.Run(37, 0.3f, -0.2f);
    for(float level : f.engine.GetState().playback_levels)
        CHECK(level == 0.0f);
    f.Process(0.8f, 0.7f);
    const auto levels = f.engine.GetState().playback_levels;
    for(size_t track = 0; track < levels.size(); ++track)
        NEAR(levels[track], track == 2 ? 0.5f : 0.0f, 1e-7f);
    NEAR(f.engine.ReadSample(37, 2), 1.3f, 1e-6f);
}

void PlaybackActivityIsIndependentOfPotsAndDucking()
{
    Fixture muted;
    Fixture audible;
    muted.Prime(2, 0.125f);
    audible.Prime(2, 0.125f);
    audible.controls.pots[2] = 1.0f;
    audible.controls.overdub[7] = true;
    muted.Apply();
    audible.Apply();
    const float muted_output = muted.Run(120);
    const float audible_output = audible.Run(120);
    CHECK(muted_output == 0.0f);
    CHECK(audible_output > 0.0f);
    NEAR(muted.engine.GetState().duck_gain, 1.0f, 0.0f);
    NEAR(audible.engine.GetState().duck_gain, config::kDuckGain, 1e-7f);
    const auto muted_levels = muted.engine.GetState().playback_levels;
    const auto audible_levels = audible.engine.GetState().playback_levels;
    for(size_t track = 0; track < muted_levels.size(); ++track)
    {
        NEAR(muted_levels[track], audible_levels[track], 0.0f);
        NEAR(muted_levels[track], track == 2 ? 0.125f : 0.0f, 1e-7f);
    }
}

void PlaybackActivityHasImmediateAttackReleaseAndReset()
{
    Fixture f;
    f.Arm();
    f.Run(1000);
    f.Raw(0, 3) = -0.5f;
    f.Raw(1, 3) = 0.75f;
    f.Process();
    NEAR(f.engine.GetState().playback_levels[3], 0.5f, 1e-7f);
    f.Process();
    NEAR(f.engine.GetState().playback_levels[3], 0.75f, 1e-7f);
    for(size_t track = 0; track < config::kTrackCount; ++track)
        if(track != 3)
            CHECK(f.engine.GetState().playback_levels[track] == 0.0f);
    f.Raw(0, 3) = 0.0f;
    f.Raw(1, 3) = 0.0f;
    const auto release_samples = static_cast<uint32_t>(
        config::kPlaybackLedReleaseSeconds * Fixture::kSampleRate + 0.5f);
    f.Run(release_samples);
    NEAR(f.engine.GetState().playback_levels[3], 0.75f / std::exp(1.0f), 3e-6f);
    f.Run(release_samples * 14);
    CHECK(f.engine.GetState().playback_levels[3] == 0.0f);

    f.Raw(f.engine.GetState().position, 3) = 0.5f;
    f.Process();
    NEAR(f.engine.GetState().playback_levels[3], 0.5f, 1e-7f);
    f.controls.length_down_held = true;
    f.controls.length_down_pressed = true;
    f.Apply(); // An unchanged lower-bound request must preserve the envelope.
    NEAR(f.engine.GetState().playback_levels[3], 0.5f, 1e-7f);
    f.controls.length_down_held = false;
    f.controls.length_down_pressed = false;
    f.controls.length_up_held = true;
    f.controls.length_up_pressed = true;
    f.Apply();
    CHECK(f.engine.GetState().length_seconds == 2);
    for(float level : f.engine.GetState().playback_levels)
        CHECK(level == 0.0f);
}

void IoLevelMeterTracksAbsolutePeaksAndPreservesHeadroom()
{
    looper::LevelMeter meter(1000.0f);
    CHECK(meter.Value() == 0.0f);
    CHECK(meter.Process(0.0f) == 0.0f);
    NEAR(meter.Process(-0.25f), 0.25f, 0.0f);
    NEAR(meter.Value(), 0.25f, 0.0f);
    NEAR(meter.Process(0.5f), 0.5f, 0.0f);
    NEAR(meter.Process(-0.9f), 0.9f, 0.0f);
    NEAR(meter.Process(1.5f), 1.5f, 0.0f);
    NEAR(meter.Value(), 1.5f, 0.0f);
    meter.Clear();
    CHECK(meter.Value() == 0.0f);
    CHECK(meter.Process(0.0f) == 0.0f);
    NEAR(meter.Process(-0.2f), 0.2f, 0.0f);
}

void LoopMixExcludesLiveInputAndFreshRecordedMaterial()
{
    Fixture f;
    CHECK(f.engine.LoopMix() == 0.0f);
    f.Arm();
    f.controls.pots.fill(1.0f);
    f.Apply();
    NEAR(f.Process(0.3f, 0.1f), 0.2f, 1e-7f);
    CHECK(f.engine.LoopMix() == 0.0f);
    f.controls.overdub[0] = true;
    f.Apply();
    CHECK(f.Run(999, 0.2f, 0.7f) > 0.0f);
    CHECK(f.engine.GetState().position == 0);
    CHECK(f.engine.LoopMix() == 0.0f);
    f.Process(0.2f, 0.7f);
    CHECK(f.engine.LoopMix() == 0.0f);
    f.Process(0.8f, -0.3f);
    NEAR(f.engine.LoopMix(), 0.2f, 1e-6f);
    NEAR(f.engine.ReadSample(1, 0), 1.0f, 1e-6f);
}

void LoopMixIsTheSignedPotWeightedSumBeforeOutputGains()
{
    Fixture f(2);
    f.Arm();
    f.Run(2000);
    for(uint32_t frame = 0; frame < 2000; ++frame)
    {
        f.Raw(frame, 0) = 0.6f;
        f.Raw(frame, 1) = -0.4f;
        f.Raw(frame, 2) = 0.2f;
        f.Raw(frame, 3) = -0.1f;
    }
    f.controls.pots.fill(1.0f);
    f.Apply();
    NEAR(f.Run(120), 0.15f, 1e-6f);
    NEAR(f.engine.LoopMix(), 0.3f, 1e-6f);
    f.controls.pots[2] = 0.5025f; // Quadratic taper gives one-quarter gain.
    f.Apply();
    f.Run(200, 0.8f, -0.2f);
    NEAR(f.engine.LoopMix(), 0.15f, 1e-6f);
    f.Process(-4.0f, 3.0f);
    NEAR(f.engine.LoopMix(), 0.15f, 1e-6f);
    NEAR(f.Process(10.0f, 10.0f), 1.0f, 0.0f);
    NEAR(f.engine.LoopMix(), 0.15f, 1e-6f);
    f.controls.overdub[7] = true;
    f.Apply();
    NEAR(f.Run(5), 0.075f * config::kDuckGain, 1e-6f);
    NEAR(f.engine.LoopMix(), 0.15f, 1e-6f);
    f.controls.length_down_held = true;
    f.controls.length_down_pressed = true;
    f.Apply();
    CHECK(f.engine.GetState().length_seconds == 1);
    CHECK(f.engine.LoopMix() == 0.0f);
}

void MutedLoopMixIsSilentWhileTrackActivityPersists()
{
    Fixture f;
    f.Prime(4, -0.5f);
    f.Apply();
    CHECK(f.Run(120) == 0.0f);
    CHECK(f.engine.LoopMix() == 0.0f);
    NEAR(f.engine.GetState().playback_levels[4], 0.5f, 1e-7f);
    f.controls.pots[4] = 1.0f;
    f.Apply();
    NEAR(f.Run(120), -0.25f, 1e-7f);
    NEAR(f.engine.LoopMix(), -0.5f, 1e-7f);
    f.controls.pots[4] = 0.0f;
    f.Apply();
    CHECK(f.Run(200) == 0.0f);
    CHECK(f.engine.LoopMix() == 0.0f);
    NEAR(f.engine.GetState().playback_levels[4], 0.5f, 1e-7f);
}

void IoLevelMeterReleaseUsesRealTimeAndReachesExactSilence()
{
    for(unsigned sample_rate : {1000U, 2000U})
    {
        looper::LevelMeter meter(static_cast<float>(sample_rate));
        meter.Process(-0.75f);
        const auto release_samples = static_cast<unsigned>(
            config::kIoMeterReleaseSeconds * sample_rate + 0.5f);
        for(unsigned sample = 0; sample < release_samples; ++sample)
            meter.Process(0.0f);
        NEAR(meter.Value(), 0.75f / std::exp(1.0f), 6e-6f);
        for(unsigned sample = 0; sample < release_samples * 14; ++sample)
            meter.Process(0.0f);
        CHECK(meter.Value() == 0.0f);
    }
}

void LedCentersAndMidpointsMatchSelectedProfile()
{
    constexpr uint32_t length = 16000;
    for(size_t center = 0; center < 16; ++center)
    {
        const auto weights = looper::LedWeights(static_cast<uint32_t>(center) * 1000,
                                                length);
        for(size_t led = 0; led < weights.size(); ++led)
        {
            const float expected = led == center ? 0.75f
                : (led == (center + 15) % 16 || led == (center + 1) % 16
                       ? 0.125f : 0.0f);
            NEAR(weights[led], expected, 1e-7f);
        }
        const auto midpoint = looper::LedWeights(
            static_cast<uint32_t>(center) * 1000 + 500, length);
        for(size_t led = 0; led < midpoint.size(); ++led)
            NEAR(midpoint[led],
                 led == center || led == (center + 1) % 16 ? 0.5f : 0.0f, 1e-7f);
    }
}

void LedProfileIsLocalNormalizedAndContinuous()
{
    constexpr uint32_t length = 160000;
    for(uint32_t position = 0; position < length; position += 13)
    {
        const auto weights = looper::LedWeights(position, length);
        float sum = 0.0f;
        size_t active = 0;
        for(float weight : weights)
        {
            CHECK(weight >= 0.0f);
            CHECK(weight <= 0.75f + 1e-6f);
            sum += weight;
            active += weight > 0.0f ? 1U : 0U;
        }
        NEAR(sum, 1.0f, 2e-6f);
        CHECK(active <= 3);
        const auto next = looper::LedWeights((position + 1) % length, length);
        for(size_t led = 0; led < weights.size(); ++led)
            CHECK(std::fabs(weights[led] - next[led]) < 0.0002f);
    }
    const auto first = looper::LedWeights(0, length);
    const auto last = looper::LedWeights(length - 1, length);
    const auto wrapped = looper::LedWeights(length, length);
    for(size_t led = 0; led < first.size(); ++led)
    {
        NEAR(last[led], first[led], 0.0002f);
        NEAR(wrapped[led], first[led], 0.0f);
    }
    for(float weight : looper::LedWeights(0, 0))
        CHECK(weight == 0.0f);
}

void RawLedPwmPreservesTheThreeLampBlend()
{
    CHECK(looper::LedPwm(-1.0f) == 0);
    CHECK(looper::LedPwm(0.0f) == 0);
    CHECK(looper::LedPwm(0.125f) == 512);
    CHECK(looper::LedPwm(0.5f) == 2048);
    CHECK(looper::LedPwm(0.75f) == 3071);
    CHECK(looper::LedPwm(1.0f) == 4095);
    CHECK(looper::LedPwm(2.0f) == 4095);
    CHECK(looper::LedPwm(std::numeric_limits<float>::quiet_NaN()) == 0);
    CHECK(looper::LedPwm(-std::numeric_limits<float>::infinity()) == 0);
    CHECK(looper::LedPwm(std::numeric_limits<float>::infinity()) == 4095);

    const auto center = looper::LedWeights(0, 16000);
    for(size_t led = 0; led < center.size(); ++led)
    {
        const uint16_t expected = led == 0 ? 3071
            : (led == 1 || led == 15 ? 512 : 0);
        CHECK(looper::LedPwm(center[led]) == expected);
    }
    const auto midpoint = looper::LedWeights(500, 16000);
    for(size_t led = 0; led < midpoint.size(); ++led)
        CHECK(looper::LedPwm(midpoint[led]) == (led == 0 || led == 1 ? 2048 : 0));

    // The adapter may introduce only nearest-count quantization, preserving
    // the requested shape rather than applying a second brightness curve.
    for(uint32_t position = 0; position < 16000; position += 29)
        for(float weight : looper::LedWeights(position, 16000))
            CHECK(std::fabs(static_cast<double>(looper::LedPwm(weight))
                            - static_cast<double>(weight) * 4095.0) <= 0.5005);
}

looper::UiSnapshot SnapshotForEpoch(uint32_t epoch)
{
    looper::UiSnapshot snapshot;
    snapshot.position = epoch;
    snapshot.length_frames = epoch + 1;
    snapshot.mode_bits = epoch ^ 0x55aa55aaU;
    snapshot.flags = ~epoch;
    snapshot.max_callback_ticks = epoch * 3;
    snapshot.callback_count = epoch * 5;
    snapshot.deadline_misses = epoch / 7;
    snapshot.benchmark_phase = epoch % 11;
    for(size_t track = 0; track < snapshot.track_pwm.size(); ++track)
        snapshot.track_pwm[track] = (epoch * static_cast<uint32_t>(track + 3))
                                   ^ (0x12345678U + static_cast<uint32_t>(track));
    snapshot.recording_level = (epoch * 17U) & 0xffffU;
    snapshot.loop_mix_level = (epoch * 29U + 12345U) & 0xffffU;
    snapshot.armed_mode_bits = (epoch * 43U) ^ 0xa5a5U;
    return snapshot;
}

bool IsCoherent(const looper::UiSnapshot& actual)
{
    const auto expected = SnapshotForEpoch(actual.position);
    return actual.length_frames == expected.length_frames
           && actual.mode_bits == expected.mode_bits
           && actual.flags == expected.flags
           && actual.max_callback_ticks == expected.max_callback_ticks
           && actual.callback_count == expected.callback_count
           && actual.deadline_misses == expected.deadline_misses
           && actual.benchmark_phase == expected.benchmark_phase
           && actual.track_pwm == expected.track_pwm
           && actual.recording_level == expected.recording_level
           && actual.loop_mix_level == expected.loop_mix_level
           && actual.armed_mode_bits == expected.armed_mode_bits;
}

void UiSnapshotsRemainCoherentUnderConcurrentPublication()
{
    looper::UiMailbox mailbox;
    mailbox.Publish(SnapshotForEpoch(0));
    std::atomic<bool> done{false};
    std::atomic<bool> reader_started{false};
    std::thread writer([&]() {
        for(uint32_t epoch = 1; epoch <= 50000; ++epoch)
        {
            mailbox.Publish(SnapshotForEpoch(epoch));
            // Make the first overlapping read deterministic, then stress the
            // uncoordinated path. This rendezvous is outside Publish itself.
            if(epoch == 1)
                while(!reader_started.load(std::memory_order_acquire))
                    std::this_thread::yield();
        }
        done.store(true, std::memory_order_release);
    });
    bool coherent = true;
    size_t accepted = 0;
    looper::UiSnapshot snapshot;
    while(!done.load(std::memory_order_acquire))
    {
        if(mailbox.Read(snapshot))
        {
            ++accepted;
            coherent = coherent && IsCoherent(snapshot);
            if(snapshot.position != 0)
                reader_started.store(true, std::memory_order_release);
        }
    }
    writer.join();
    CHECK(mailbox.Read(snapshot));
    CHECK(IsCoherent(snapshot));
    CHECK(snapshot.position == 50000);
    CHECK(coherent);
    CHECK(accepted != 0);
}

struct TestCase
{
    const char* name;
    void (*run)();
};
} // namespace

int main()
{
    const TestCase cases[] = {
        {"gate startup requires stable low before recording", GateRequiresAStableLowBeforeItsFirstRecordingRise},
        {"gate rejects short pulses and retains held-state glitches", GateRejectsShortPulsesAndRetainsHoldsAcrossLowGlitches},
        {"gate latches track and mode at the recognized rise", GateSelectionIsLatchedAtTheRecognizedRisingEdge},
        {"gate validates selection and preserves other controls", GateIgnoresInvalidSelectionsAndPreservesNonRecordingControls},
        {"gate captures one track at full overwrite/overdub gain", GateCapturesOnlyTheSelectedTrackAtFullRecordingGain},
        {"queued gate selection cannot bypass reset inhibition", QueuedGateSelectionCannotBypassLengthResetInhibition},
        {"recording key requires a stable boot release", RecordingKeyRequiresAFullBootRelease},
        {"recording key retains a hold across release bounce", RecordingKeyIgnoresReleaseGlitchesWhileHeld},
        {"recording key rejects sub-debounce presses", RecordingKeyRejectsShortPresses},
        {"capture survives bounce and stops at debounced release", RecordingCaptureSurvivesBounceAndEndsAtDebouncedRelease},
        {"recording bounce cannot bypass boot/reset inhibition", RecordingBounceCannotBypassBootOrResetInhibition},
        {"logical bounded initialization and direct monitoring", StartupIsLogicalAndBounded},
        {"independent boot-key release inhibition", BootKeysRequireIndependentRelease},
        {"shared silent timeline and exact wrap", TimelineContinuesWhenSilentAndMuted},
        {"partial overwrite and immediate capture release", PartialOverwriteAndReleaseHaveNoCaptureTail},
        {"additive overdubbing across laps", OverdubAddsAcrossLapsWithoutNormalizing},
        {"unclamped internal float headroom", InternalStorageCanExceedOutputRange},
        {"overwrite held across multiple laps", OverwriteReplacesAcrossMultipleLaps},
        {"mixed track modes and overwrite precedence", MixedModesAndSameTrackPriority},
        {"overdub old-sample monitor compensation", OverdubMonitorUsesOldSampleAndOneDirectPath},
        {"overwrite audition ramp separate from capture", OverwriteMonitorRampsIndependentlyOfCapture},
        {"quadratic pot taper and exact endpoints", PotTaperHasExactMuteAndUnityEndpoints},
        {"storage independent of pots and ducking", StorageIgnoresPlaybackVolumeAndDucking},
        {"single global duck and interrupted linear ramps", GlobalDuckHasOneTargetAndLinearRetargeting},
        {"clamp-before-duck and readable clipping hold", OutputProtectionPrecedesDuckingAndHoldsClipStatus},
        {"length reset, direct monitoring and held-key inhibition", LengthResetClearsLogicallyAndInhibitsHeldKeys},
        {"per-key rather than per-track reset inhibition", ResetInhibitionIsPerKeyRatherThanPerTrack},
        {"shrink/expand and first-lap recording survival", ShrinkAndExpandNeverResurrectStaleSamples},
        {"length boundaries and simultaneous-button no-ops", LengthLimitsAndBothButtonsAreCompleteNoOps},
        {"playback activity excludes live input and fresh capture", PlaybackActivityIgnoresLiveInputAndFreshCapture},
        {"playback activity is independent of pots and ducking", PlaybackActivityIsIndependentOfPotsAndDucking},
        {"playback activity attack, release, isolation and reset", PlaybackActivityHasImmediateAttackReleaseAndReset},
        {"I/O meter absolute peaks, headroom and clearing", IoLevelMeterTracksAbsolutePeaksAndPreservesHeadroom},
        {"I/O meter timed release and exact silence", IoLevelMeterReleaseUsesRealTimeAndReachesExactSilence},
        {"loop mix excludes live input and fresh capture", LoopMixExcludesLiveInputAndFreshRecordedMaterial},
        {"loop mix signed sum precedes master, clip and duck", LoopMixIsTheSignedPotWeightedSumBeforeOutputGains},
        {"muted loop mix stays silent with track activity", MutedLoopMixIsSilentWhileTrackActivityPersists},
        {"LED centers, midpoints and perimeter wrap", LedCentersAndMidpointsMatchSelectedProfile},
        {"LED normalization, locality and continuity", LedProfileIsLocalNormalizedAndContinuous},
        {"raw PWM preserves LED neighbors and blend", RawLedPwmPreservesTheThreeLampBlend},
        {"coherent concurrent UI snapshots", UiSnapshotsRemainCoherentUnderConcurrentPublication},
    };

    size_t failures = 0;
    for(const auto& test : cases)
    {
        try
        {
            test.run();
            std::cout << "PASS " << test.name << '\n';
        }
        catch(const std::exception& error)
        {
            ++failures;
            std::cerr << "FAIL " << test.name << ": " << error.what() << '\n';
        }
    }
    constexpr size_t count = sizeof(cases) / sizeof(cases[0]);
    std::cout << count - failures << '/' << count << " host acceptance checks passed\n";
    return failures == 0 ? 0 : 1;
}
