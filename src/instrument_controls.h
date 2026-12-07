#pragma once

#include "control_mapping.h"
#include "engine.h"
#include "gate_recorder.h"
#include "selection_key.h"

#include <array>
#include <cstddef>

namespace looper
{
// One SDK control scan. Key inputs are the SDK's paired debounced edges;
// the external recording gate is raw and receives its own stable-state debounce.
struct ControlInputs
{
    std::array<bool, config::kTrackCount * 2> key_press_edges{};
    std::array<bool, config::kTrackCount * 2> key_release_edges{};
    std::array<float, config::kTrackCount> pots{};
    bool raw_gate_high = false;
    bool length_down_held = false;
    bool length_up_held = false;
    bool length_down_pressed = false;
    bool length_up_pressed = false;
};

// Board-independent routing called once at each 1 kHz audio-block boundary.
// Hardware sampling and sample-buffer mutation remain in their owning modules.
class InstrumentControls
{
  public:
    Controls Process(const ControlInputs& input)
    {
        std::array<bool, config::kTrackCount * 2> newly_pressed{};
        for(std::size_t key = 0; key < selection_keys_.size(); ++key)
        {
            const bool was_held = selection_keys_[key].Held();
            selection_keys_[key].Update(input.key_press_edges[key],
                                         input.key_release_edges[key]);
            newly_pressed[key] = !was_held && selection_keys_[key].Held();
        }

        // Lowest track wins simultaneous fresh presses. On that same track,
        // overwrite takes precedence. Selection precedes this scan's gate rise.
        for(std::size_t track = 0; track < config::kTrackCount; ++track)
        {
            if(newly_pressed[field_mapping::kOverwriteKeys[track]])
            {
                gate_recorder_.Select(track, TrackMode::Overwrite);
                break;
            }
            if(newly_pressed[field_mapping::kOverdubKeys[track]])
            {
                gate_recorder_.Select(track, TrackMode::Overdub);
                break;
            }
        }
        gate_recorder_.UpdateGate(input.raw_gate_high);

        Controls controls;
        controls.pots = input.pots;
        controls.length_down_pressed = input.length_down_pressed;
        controls.length_up_pressed = input.length_up_pressed;
        // SDK RisingEdge can precede Pressed by one scan. Treat that edge as
        // held too, so simultaneous length-button recognition stays coherent.
        controls.length_down_held = input.length_down_held || input.length_down_pressed;
        controls.length_up_held = input.length_up_held || input.length_up_pressed;
        gate_recorder_.Apply(controls);
        return controls;
    }

    RecordingSelection Armed() const { return gate_recorder_.Armed(); }
    RecordingSelection Active() const { return gate_recorder_.Active(); }
    bool GateHeld() const { return gate_recorder_.GateHeld(); }
    bool WaitingForLow() const { return gate_recorder_.WaitingForLow(); }

  private:
    std::array<SelectionKeyLatch, config::kTrackCount * 2> selection_keys_;
    GateRecorder gate_recorder_;
};
}
