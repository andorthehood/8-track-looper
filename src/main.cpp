#include "config.h"
#include "engine.h"
#include "field_mapping.h"
#include "field_ui.h"
#include "gate_recorder.h"
#include "led_profile.h"
#include "level_meter.h"
#include "selection_key.h"
#include "ui_mailbox.h"

#include "daisy_field.h"

#include <atomic>
#include <array>

// Non-cached status window for non-halting SWD reads; no DMA or audio samples
// use this region. UI synchronization separately uses the atomic mailbox.
struct LooperDebugStatus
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
extern "C"
{
LooperDebugStatus DTCM_MEM_SECTION looper_debug;
volatile std::uint32_t DTCM_MEM_SECTION looper_debug_request;
}

namespace
{
daisy::DaisyField hw;
looper::FieldUi field_ui(hw);
alignas(32) float DSY_SDRAM_BSS samples[looper::config::kMaxFrames
                                      * looper::config::kTrackCount];
looper::Engine* engine = nullptr;
looper::UiMailbox mailbox;
std::array<looper::SelectionKeyLatch, 16> selection_keys;
looper::GateRecorder gate_recorder;
std::array<looper::LevelMeter, 2> io_meters;
std::atomic<std::uint32_t> led_updates{0};
std::atomic<std::uint32_t> oled_updates{0};
std::uint32_t callback_count = 0;
std::uint32_t maximum_ticks = 0;
std::uint32_t deadline_misses = 0;
std::uint32_t ticks_per_block = 0;
std::uint32_t tick_hz = 0;

looper::Controls ReadControls()
{
    // ADC DMA supplies raw pot values independently; the engine owns smoothing.
    hw.ProcessDigitalControls();
    std::array<bool, 16> key_pressed{};
    for(std::size_t key = 0; key < selection_keys.size(); ++key)
    {
        const bool was_held = selection_keys[key].Held();
        selection_keys[key].Update(hw.KeyboardRisingEdge(key),
                                   hw.KeyboardFallingEdge(key));
        key_pressed[key] = !was_held && selection_keys[key].Held();
    }
    // At most one new selection per scan; lowest track wins simultaneous keys,
    // and overwrite takes precedence over overdub for that same track.
    for(std::size_t track = 0; track < looper::config::kTrackCount; ++track)
    {
        if(key_pressed[looper::field_mapping::kOverwriteKeys[track]])
        {
            gate_recorder.Select(track, looper::TrackMode::Overwrite);
            break;
        }
        if(key_pressed[looper::field_mapping::kOverdubKeys[track]])
        {
            gate_recorder.Select(track, looper::TrackMode::Overdub);
            break;
        }
    }
    gate_recorder.UpdateGate(hw.gate_in.State());
    looper::Controls controls;
    for(std::size_t track = 0; track < looper::config::kTrackCount; ++track)
    {
        // Field helpers retain the physical mux order. Raw normalized values
        // reach unity and let the engine own the specified 10 ms smoothing.
        controls.pots[track] = hw.GetKnob(track)->GetRawFloat();
    }
    auto& down = hw.sw[daisy::DaisyField::SW_1];
    auto& up = hw.sw[daisy::DaisyField::SW_2];
    controls.length_down_pressed = down.RisingEdge();
    controls.length_up_pressed = up.RisingEdge();
    // The SDK recognizes RisingEdge one scan before Pressed becomes true.
    controls.length_down_held = down.Pressed() || controls.length_down_pressed;
    controls.length_up_held = up.Pressed() || controls.length_up_pressed;
    gate_recorder.Apply(controls);
    return controls;
}

std::uint32_t BenchmarkControls(looper::Controls& controls)
{
#if LOOPER_BENCHMARK
    controls = looper::Controls{};
    controls.pots.fill(1.0f);
    if(callback_count < 100)
        return 0; // Arm keys and settle gains before the stress workload.
    if(callback_count < 30100)
    {
        controls.overdub.fill(true); // Complete the 30-second first lap.
        return 1;
    }
    if(callback_count < 35100)
        return 2; // Eight-track playback.
    if(callback_count < 40100)
    {
        controls.overwrite.fill(true);
        return 3;
    }
    controls.overdub.fill(true);
    return 4; // Eight simultaneous overdubs on initialized storage.
#else
    (void)controls;
    return 0;
#endif
}

void AudioCallback(daisy::AudioHandle::InputBuffer in,
                   daisy::AudioHandle::OutputBuffer out,
                   std::size_t size)
{
    const auto started = daisy::System::GetTick();
    auto controls = ReadControls();
    const auto phase = BenchmarkControls(controls);
    engine->BeginBlock(controls);
    for(std::size_t i = 0; i < size; ++i)
    {
        float recording_source = in[looper::config::kRecordingInputChannel][i];
        float mono = 0.0f;
#if LOOPER_BENCHMARK
        recording_source = ((callback_count * size + i) & 32u) ? 0.1f : -0.1f;
        // Exercise all calculations and SDRAM while muting physical outputs.
        engine->Process(recording_source, -recording_source * 0.5f);
#else
        mono = engine->Process(
            recording_source, in[looper::config::kPassthroughInputChannel][i]);
#endif
        io_meters[0].Process(looper::config::kRecordingGain * recording_source);
        io_meters[1].Process(engine->LoopMix());
        out[0][i] = out[1][i] = mono;
    }
    ++callback_count;
    const auto state = engine->GetState();
    looper::UiSnapshot snapshot;
    snapshot.position = state.position;
    snapshot.length_frames = state.length_frames;
    for(std::size_t track = 0; track < looper::config::kTrackCount; ++track)
    {
        snapshot.mode_bits |= static_cast<std::uint32_t>(state.modes[track])
                              << (track * 2);
        snapshot.track_pwm[track] = looper::LedPwm(
            state.playback_levels[track] / looper::config::kPlaybackLedFullScale);
    }
    snapshot.flags = state.clipped ? 1u : 0u;
    if(gate_recorder.GateHeld())
    {
        snapshot.flags |= 2u;
        if(!state.recording)
            snapshot.flags |= 4u;
    }
    const auto armed = gate_recorder.Armed();
    if(armed.valid)
        snapshot.armed_mode_bits = static_cast<std::uint32_t>(armed.mode)
                                   << (armed.track * 2);
    const auto encode_level = [](float level) -> std::uint32_t {
        if(!(level > 0.0f))
            return 0;
        if(level >= 1.0f)
            return 65535;
        return static_cast<std::uint32_t>(level * 65535.0f + 0.5f);
    };
    snapshot.recording_level = encode_level(io_meters[0].Value());
    snapshot.loop_mix_level = encode_level(io_meters[1].Value());

    // Publish before the final timing sample, so the recorded interval includes
    // controls, engine work, and coherent UI publication. Debug timing below
    // describes the previous callback.
    mailbox.Publish(snapshot);
    // One-shot probe captures remain stable across slow USB/SWD reads. The
    // debugger requests a fresh copy; the ISR never waits for the debugger.
    if(looper_debug_request != 0)
    {
        ++looper_debug.sequence;
        __DMB();
        looper_debug.magic = 0x38544c50; // "8TLP"
        looper_debug.version = 1;
        looper_debug.callback_count = callback_count;
        looper_debug.max_callback_ticks = maximum_ticks;
        looper_debug.tick_hz = tick_hz;
        looper_debug.deadline_misses = deadline_misses;
        looper_debug.benchmark_phase = phase;
        looper_debug.length_frames = state.length_frames;
        looper_debug.position = state.position;
        looper_debug.mode_bits = snapshot.mode_bits;
        looper_debug.flags = snapshot.flags | (snapshot.armed_mode_bits << 8);
        looper_debug.led_updates = led_updates.load(std::memory_order_relaxed);
        looper_debug.oled_updates = oled_updates.load(std::memory_order_relaxed);
        looper_debug.benchmark_enabled = LOOPER_BENCHMARK;
        __DMB();
        ++looper_debug.sequence;
        __DMB();
        looper_debug_request = 0;
    }
    const auto elapsed = daisy::System::GetTick() - started;
    if(elapsed > maximum_ticks)
        maximum_ticks = elapsed;
    if(elapsed >= ticks_per_block)
        ++deadline_misses;
}

}

int main()
{
    hw.Init();
    hw.SetAudioSampleRate(daisy::SaiHandle::Config::SampleRate::SAI_48KHZ);
    hw.SetAudioBlockSize(looper::config::kBlockSize);
    hw.gate_out.Write(true); // Buffered gate voltage for a series loopback switch.
    hw.SetCvOut1(0);
    hw.SetCvOut2(0);
    hw.led_driver.SetAllTo(0.0f);
    hw.led_driver.SwapBuffersAndTransmit();
    hw.display.Fill(false);
    hw.display.Update();

    // No sample memory is read or cleared by the constructor. The audio head
    // owns the bounded initialization frontier after SDRAM is initialized.
    looper::EngineSettings settings;
#if LOOPER_BENCHMARK
    settings.initial_length_seconds = looper::config::kMaxLengthSeconds;
#endif
    static looper::Engine loop_engine(samples, looper::config::kMaxFrames, settings);
    engine = &loop_engine;
    tick_hz = daisy::System::GetTickFreq();
    ticks_per_block = static_cast<std::uint32_t>(
        static_cast<std::uint64_t>(tick_hz) * looper::config::kBlockSize
        / looper::config::kSampleRate);
    looper_debug = LooperDebugStatus{};
    looper_debug_request = 1;
    hw.StartAdc();
    hw.StartAudio(AudioCallback);

    looper::UiSnapshot state;
    std::uint32_t led_time = daisy::System::GetNow();
    std::uint32_t oled_time = led_time;
    while(true)
    {
        mailbox.Read(state);
        const auto now = daisy::System::GetNow();
        if(now - led_time >= 1000 / looper::config::kLedUpdateHz)
        {
            led_time = now;
            field_ui.UpdateLeds(state);
            led_updates.fetch_add(1, std::memory_order_relaxed);
        }
        if(now - oled_time >= 1000 / looper::config::kOledUpdateHz)
        {
            oled_time = now;
            field_ui.UpdateOled(state, LOOPER_BENCHMARK != 0);
            oled_updates.fetch_add(1, std::memory_order_relaxed);
        }
    }
}
