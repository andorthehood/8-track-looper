#pragma once

namespace looper
{
// Retain the SDK's debounced held state between its paired key edges. A raw
// release bounce must not stop recording or rearm a key inhibited by the engine.
class RecordingKey
{
  public:
    void Update(bool press_edge, bool release_edge)
    {
        if(release_edge)
            held_ = false;
        else if(press_edge)
            held_ = true;
    }

    bool Held() const { return held_; }

  private:
    // Stay held until the SDK recognizes a debounced release. Together with the
    // engine's startup inhibition, this prevents a boot-held key from recording.
    // The SDK supplies all timing; this latch adds no filter or capture envelope.
    bool held_ = true;
};
} // namespace looper
