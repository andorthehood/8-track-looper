#include "engine.h"
#include "instrument_controls.h"

#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

namespace
{
using looper::ControlInputs;
using looper::Controls;
using looper::InstrumentControls;
using looper::TrackMode;
namespace config = looper::config;

void Require(bool condition, const char* expression, int line)
{
    if(!condition)
        throw std::runtime_error("line " + std::to_string(line) + ": " + expression);
}

#define CHECK(expression) Require((expression), #expression, __LINE__)

struct Fixture
{
    InstrumentControls router;
    ControlInputs input{};
    Controls output{};

    const Controls& Tick()
    {
        output = router.Process(input);
        input.key_press_edges.fill(false);
        input.key_release_edges.fill(false);
        input.length_down_pressed = false;
        input.length_up_pressed = false;
        return output;
    }

    void RepeatGate(bool high, unsigned scans)
    {
        input.raw_gate_high = high;
        for(unsigned scan = 0; scan < scans; ++scan)
            Tick();
    }

    void ReleasedStartup()
    {
        input.key_release_edges.fill(true);
        RepeatGate(false, config::kGateDebounceScans);
    }

    void Press(std::size_t key)
    {
        input.key_press_edges[key] = true;
        Tick();
    }
};

void CheckCapture(const Controls& controls, bool valid, std::size_t track = 0,
                  TrackMode mode = TrackMode::Playback)
{
    for(std::size_t candidate = 0; candidate < config::kTrackCount; ++candidate)
    {
        CHECK(controls.overwrite[candidate]
              == (valid && candidate == track && mode == TrackMode::Overwrite));
        CHECK(controls.overdub[candidate]
              == (valid && candidate == track && mode == TrackMode::Overdub));
    }
}

void AllPhysicalKeysSelectTheirTrackAndMode()
{
    for(std::size_t key = 0; key < 16; ++key)
    {
        Fixture f;
        f.ReleasedStartup();
        f.Press(key);
        const auto track = key % 8;
        const auto mode = key < 8 ? TrackMode::Overdub : TrackMode::Overwrite;
        CHECK(f.router.Armed().valid);
        CHECK(f.router.Armed().track == track);
        CHECK(f.router.Armed().mode == mode);
        f.RepeatGate(true, config::kGateDebounceScans);
        CHECK(f.router.Active().valid);
        CheckCapture(f.output, true, track, mode);
    }
}

void SimultaneousKeysUseTrackThenModePriority()
{
    Fixture tracks;
    tracks.ReleasedStartup();
    tracks.input.key_press_edges[7] = true; // A8: track 8 overdub.
    tracks.input.key_press_edges[10] = true; // B3: track 3 overwrite.
    tracks.input.key_press_edges[0] = true; // A1: track 1 overdub.
    tracks.Tick();
    CHECK(tracks.router.Armed().track == 0);
    CHECK(tracks.router.Armed().mode == TrackMode::Overdub);

    Fixture modes;
    modes.ReleasedStartup();
    modes.input.key_press_edges[3] = true; // A4 and B4 arrive together.
    modes.input.key_press_edges[11] = true;
    modes.input.key_press_edges[7] = true;
    modes.Tick();
    CHECK(modes.router.Armed().track == 3);
    CHECK(modes.router.Armed().mode == TrackMode::Overwrite);
}

void SelectionPrecedesGateRiseWithinTheSameScan()
{
    Fixture f;
    f.ReleasedStartup();
    f.RepeatGate(true, config::kGateDebounceScans - 1);
    f.input.key_press_edges[5] = true; // A6 arrives on the recognized rise.
    f.Tick();
    CHECK(f.router.GateHeld());
    CHECK(f.router.Armed().track == 5);
    CHECK(f.router.Active().track == 5);
    CheckCapture(f.output, true, 5, TrackMode::Overdub);
}

void BootHeldKeysRequireReleaseAndANewPress()
{
    Fixture f;
    f.input.raw_gate_high = true;
    f.input.key_press_edges[10] = true;
    f.Tick();
    CHECK(!f.router.Armed().valid);
    f.input.key_release_edges[10] = true;
    f.Tick();
    f.Press(10);
    CHECK(f.router.Armed().track == 2);
    CHECK(f.router.Armed().mode == TrackMode::Overwrite);
    CHECK(f.router.WaitingForLow());
    CheckCapture(f.output, false);
    f.RepeatGate(false, config::kGateDebounceScans);
    f.RepeatGate(true, config::kGateDebounceScans);
    CheckCapture(f.output, true, 2, TrackMode::Overwrite);
}

void KeyReleasePreservesSelectionAndGatedCapture()
{
    Fixture f;
    f.ReleasedStartup();
    f.Press(9); // B2.
    CheckCapture(f.output, false);
    f.RepeatGate(true, config::kGateDebounceScans);
    f.input.key_release_edges[9] = true;
    f.Tick();
    CHECK(f.router.Armed().track == 1);
    CHECK(f.router.Active().track == 1);
    CheckCapture(f.output, true, 1, TrackMode::Overwrite);
    f.RepeatGate(false, config::kGateDebounceScans);
    CHECK(f.router.Armed().track == 1);
    CHECK(f.router.Armed().mode == TrackMode::Overwrite);
    CheckCapture(f.output, false);
}

void NewSelectionsPrepareTheNextGateCycle()
{
    Fixture f;
    f.ReleasedStartup();
    f.Press(9); // B2.
    f.RepeatGate(true, config::kGateDebounceScans);
    f.Press(6); // A7 is queued while B2 capture remains active.
    CHECK(f.router.Armed().track == 6);
    CHECK(f.router.Armed().mode == TrackMode::Overdub);
    CheckCapture(f.output, true, 1, TrackMode::Overwrite);
    f.RepeatGate(false, config::kGateDebounceScans);
    f.RepeatGate(true, config::kGateDebounceScans);
    CheckCapture(f.output, true, 6, TrackMode::Overdub);
    f.Press(14); // B7 queues a mode change on that same track.
    CheckCapture(f.output, true, 6, TrackMode::Overdub);
    f.RepeatGate(false, config::kGateDebounceScans);
    f.RepeatGate(true, config::kGateDebounceScans);
    CheckCapture(f.output, true, 6, TrackMode::Overwrite);
}

void PotAndLengthInputsKeepTheirSdkSemantics()
{
    Fixture f;
    f.ReleasedStartup();
    for(std::size_t track = 0; track < config::kTrackCount; ++track)
        f.input.pots[track] = static_cast<float>(track) / 7.0f;
    f.input.length_down_pressed = true;
    f.input.length_up_held = true;
    f.Tick();
    CHECK(f.output.pots == f.input.pots);
    CHECK(f.output.length_down_pressed);
    CHECK(f.output.length_down_held);
    CHECK(f.output.length_up_held);
    CHECK(!f.output.length_up_pressed);
    f.input.length_up_held = false;
    f.Tick();
    CHECK(!f.output.length_down_pressed);
    CHECK(!f.output.length_down_held);
    CHECK(!f.output.length_up_held);
}

looper::EngineSettings EngineSettings()
{
    looper::EngineSettings settings;
    settings.sample_rate = 1000;
    settings.initial_length_seconds = 2;
    return settings;
}

void CompleteRoutingPreservesResetInhibitionAndFreshCapture()
{
    constexpr std::size_t capacity = 1000 * config::kMaxLengthSeconds;
    std::vector<float> memory(capacity * config::kTrackCount, 17.0f);
    looper::Engine engine(memory.data(), capacity, EngineSettings());
    Fixture f;
    const auto drive = [&]() {
        engine.BeginBlock(f.Tick());
        engine.Process(0.25f, 0.75f);
    };
    f.input.key_release_edges.fill(true);
    for(unsigned scan = 0; scan < config::kGateDebounceScans; ++scan)
        drive();
    f.input.key_press_edges[8] = true; // B1.
    drive();
    f.input.raw_gate_high = true;
    for(unsigned scan = 0; scan < config::kGateDebounceScans; ++scan)
        drive();
    CHECK(engine.GetState().modes[0] == TrackMode::Overwrite);

    f.input.length_down_pressed = true;
    drive();
    CHECK(engine.GetState().length_seconds == 1);
    CHECK(!engine.GetState().recording);
    f.input.key_press_edges[1] = true; // A2 is pending during the held gate.
    drive();
    CHECK(f.router.Armed().track == 1);
    CheckCapture(f.output, true, 0, TrackMode::Overwrite);
    CHECK(!engine.GetState().recording);
    for(unsigned scan = 0; scan < 10; ++scan)
        drive();
    const auto initialized = engine.GetState().initialized_frames;
    for(std::uint32_t frame = 0; frame < initialized; ++frame)
        for(std::size_t track = 0; track < config::kTrackCount; ++track)
            CHECK(engine.ReadSample(frame, track) == 0.0f);

    f.input.raw_gate_high = false;
    for(unsigned scan = 0; scan < config::kGateDebounceScans; ++scan)
        drive();
    f.input.raw_gate_high = true;
    for(unsigned scan = 1; scan < config::kGateDebounceScans; ++scan)
        drive();
    const auto fresh_frame = engine.GetState().position;
    drive();
    CHECK(engine.GetState().modes[1] == TrackMode::Overdub);
    CHECK(engine.ReadSample(fresh_frame, 0) == 0.0f);
    CHECK(engine.ReadSample(fresh_frame, 1) == 0.25f);
}

struct TestCase
{
    const char* name;
    void (*run)();
};
}

int main()
{
    const TestCase cases[] = {
        {"all sixteen physical key mappings", AllPhysicalKeysSelectTheirTrackAndMode},
        {"simultaneous track and mode priority", SimultaneousKeysUseTrackThenModePriority},
        {"same-scan selection precedes gate rise", SelectionPrecedesGateRiseWithinTheSameScan},
        {"boot-held key release and gate startup", BootHeldKeysRequireReleaseAndANewPress},
        {"key release preserves the armed and active selection", KeyReleasePreservesSelectionAndGatedCapture},
        {"new track/mode prepares the next gate cycle", NewSelectionsPrepareTheNextGateCycle},
        {"raw pot and SDK length-switch semantics", PotAndLengthInputsKeepTheirSdkSemantics},
        {"complete routing through engine reset and fresh capture", CompleteRoutingPreservesResetInhibitionAndFreshCapture},
    };
    std::size_t failures = 0;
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
    const auto count = sizeof(cases) / sizeof(cases[0]);
    std::cout << count - failures << '/' << count << " control-routing checks passed\n";
    return failures == 0 ? 0 : 1;
}
