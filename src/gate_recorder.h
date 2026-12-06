#pragma once

#include "engine.h"

#include <cassert>
#include <cstddef>
#include <cstdint>

namespace looper
{
struct RecordingSelection
{
    bool valid = false;
    std::size_t track = 0;
    TrackMode mode = TrackMode::Playback;
};

// Converts a latched selection and a mechanical record gate into the engine's
// effective capture requests. UpdateGate is called once per 1 kHz control scan.
class GateRecorder
{
  public:
    explicit GateRecorder(std::uint32_t debounce_scans = config::kGateDebounceScans)
        : debounce_scans_(debounce_scans)
    {
        assert(debounce_scans_ > 0);
    }

    void Select(std::size_t track, TrackMode mode)
    {
        if(track >= config::kTrackCount
           || (mode != TrackMode::Overwrite && mode != TrackMode::Overdub))
            return;
        armed_.valid = true;
        armed_.track = track;
        armed_.mode = mode;
    }

    void UpdateGate(bool raw_high)
    {
        if(raw_high != candidate_high_)
        {
            candidate_high_ = raw_high;
            consistent_scans_ = 1;
        }
        else if(consistent_scans_ < debounce_scans_)
            ++consistent_scans_;

        if(consistent_scans_ < debounce_scans_ || candidate_high_ == gate_held_)
            return;

        gate_held_ = candidate_high_;
        if(!gate_held_)
        {
            active_ = RecordingSelection{};
            waiting_for_low_ = false;
        }
        else if(!waiting_for_low_)
        {
            // Selection changes during this hold only prepare the next rise.
            // Never interrupt the active hold: the engine relies on its stable
            // capture-request state to inhibit recording through a length reset.
            active_ = armed_;
        }
    }

    void Apply(Controls& controls) const
    {
        controls.overwrite.fill(false);
        controls.overdub.fill(false);
        if(!gate_held_ || waiting_for_low_ || !active_.valid)
            return;
        if(active_.mode == TrackMode::Overwrite)
            controls.overwrite[active_.track] = true;
        else if(active_.mode == TrackMode::Overdub)
            controls.overdub[active_.track] = true;
    }

    RecordingSelection Armed() const { return armed_; }
    RecordingSelection Active() const { return active_; }
    bool GateHeld() const { return gate_held_; }
    bool WaitingForLow() const { return waiting_for_low_; }

  private:
    std::uint32_t debounce_scans_;
    std::uint32_t consistent_scans_ = 0;
    bool candidate_high_ = true;
    // A gate held at startup cannot capture until a fully debounced low has
    // been seen, followed by a fresh debounced rise.
    bool gate_held_ = true;
    bool waiting_for_low_ = true;
    RecordingSelection armed_;
    RecordingSelection active_;
};
} // namespace looper
