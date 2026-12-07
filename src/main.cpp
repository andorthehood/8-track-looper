#include "benchmark_workload.h"
#include "config.h"
#include "diagnostics.h"
#include "engine.h"
#include "field_ui.h"
#include "instrument_controls.h"
#include "led_profile.h"
#include "level_meter.h"
#include "ui_mailbox.h"
#include "ui_schedule.h"

#include "daisy_field.h"

#include <array>

namespace
{
daisy::DaisyField hw;
looper::FieldUi field_ui(hw);
alignas(32) float DSY_SDRAM_BSS samples[looper::config::kMaxFrames
                                      * looper::config::kTrackCount];
looper::Engine* engine = nullptr;
looper::UiMailbox mailbox;
looper::UiPublicationSchedule publication_schedule;
looper::InstrumentControls instrument_controls;
std::array<looper::LevelMeter, 2> io_meters;
looper::Diagnostics diagnostics;

looper::Controls ReadControls()
{
    // ADC DMA supplies raw pot values independently; the engine owns smoothing.
    hw.ProcessDigitalControls();
    looper::ControlInputs input;
    for(std::size_t key = 0; key < input.key_press_edges.size(); ++key)
    {
        input.key_press_edges[key] = hw.KeyboardRisingEdge(key);
        input.key_release_edges[key] = hw.KeyboardFallingEdge(key);
    }
    input.raw_gate_high = hw.gate_in.State();
    for(std::size_t track = 0; track < looper::config::kTrackCount; ++track)
        input.pots[track] = hw.GetKnob(track)->GetRawFloat();
    auto& down = hw.sw[daisy::DaisyField::SW_1];
    auto& up = hw.sw[daisy::DaisyField::SW_2];
    input.length_down_pressed = down.RisingEdge();
    input.length_up_pressed = up.RisingEdge();
    input.length_down_held = down.Pressed();
    input.length_up_held = up.Pressed();
    return instrument_controls.Process(input);
}

void AudioCallback(daisy::AudioHandle::InputBuffer in,
                   daisy::AudioHandle::OutputBuffer out,
                   std::size_t size)
{
    const auto started = diagnostics.BeginBlock();
    auto controls = ReadControls();
    std::uint32_t phase = 0;
#if LOOPER_BENCHMARK
    phase = looper::BenchmarkWorkload::Apply(controls, diagnostics.CallbackCount());
#endif
    engine->BeginBlock(controls);
    for(std::size_t i = 0; i < size; ++i)
    {
        float recording_source = in[looper::config::kRecordingInputChannel][i];
        float mono = 0.0f;
#if LOOPER_BENCHMARK
        const auto input = looper::BenchmarkWorkload::Input(
            diagnostics.CallbackCount(), size, i);
        recording_source = input.recording;
        // Exercise all calculations and SDRAM while muting physical outputs.
        engine->Process(input.recording, input.passthrough);
#else
        mono = engine->Process(
            recording_source, in[looper::config::kPassthroughInputChannel][i]);
#endif
        io_meters[0].Process(looper::config::kRecordingGain * recording_source);
        io_meters[1].Process(engine->LoopMix());
        out[0][i] = out[1][i] = mono;
    }
    const auto state = engine->GetState();
    std::uint32_t mode_bits = 0;
    for(std::size_t track = 0; track < looper::config::kTrackCount; ++track)
        mode_bits |= static_cast<std::uint32_t>(state.modes[track]) << (track * 2);
    std::uint32_t flags = state.clipped ? 1u : 0u;
    if(instrument_controls.GateHeld())
    {
        flags |= 2u;
        if(!state.recording)
            flags |= 4u;
    }
    const auto armed = instrument_controls.Armed();
    const auto armed_mode_bits = armed.valid
        ? static_cast<std::uint32_t>(armed.mode) << (armed.track * 2) : 0u;

    if(publication_schedule.ShouldPublish(state.length_frames))
    {
        looper::UiSnapshot snapshot;
        snapshot.position = state.position;
        snapshot.length_frames = state.length_frames;
        snapshot.mode_bits = mode_bits;
        snapshot.flags = flags;
        snapshot.armed_mode_bits = armed_mode_bits;
        for(std::size_t track = 0; track < looper::config::kTrackCount; ++track)
            snapshot.track_pwm[track] = looper::LedPwm(
                state.playback_levels[track] / looper::config::kPlaybackLedFullScale);
        const auto encode_level = [](float level) -> std::uint32_t {
            if(!(level > 0.0f))
                return 0;
            if(level >= 1.0f)
                return 65535;
            return static_cast<std::uint32_t>(level * 65535.0f + 0.5f);
        };
        snapshot.recording_level = encode_level(io_meters[0].Value());
        snapshot.loop_mix_level = encode_level(io_meters[1].Value());
        mailbox.Publish(snapshot);
        diagnostics.RecordUiPublish();
    }
    // Debug captures remain current at every callback, independently of display
    // publication. Audio, controls, and meter envelopes retain their own rates.
    diagnostics.EndBlock(started, phase,
        {state.length_frames, state.position, mode_bits,
         flags | (armed_mode_bits << 8)});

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
    settings.initial_length_seconds = looper::BenchmarkWorkload::kLengthSeconds;
#endif
    static looper::Engine loop_engine(samples, looper::config::kMaxFrames, settings);
    engine = &loop_engine;
    diagnostics.Init(daisy::System::GetTickFreq(), looper::config::kSampleRate,
                     looper::config::kBlockSize);
    hw.StartAdc();
    hw.StartAudio(AudioCallback);

    looper::UiSnapshot state;
    looper::ForegroundUiSchedule ui_schedule(daisy::System::GetNow());
    while(true)
    {
        const auto due = ui_schedule.Poll(daisy::System::GetNow());
        if(!due.Any())
            continue;
        mailbox.Read(state);
        diagnostics.RecordUiRead();
        if(due.leds)
        {
            field_ui.UpdateLeds(state);
            diagnostics.RecordLedUpdate();
        }
        if(due.oled)
        {
            field_ui.UpdateOled(state, LOOPER_BENCHMARK != 0);
            diagnostics.RecordOledUpdate();
        }
    }
}
