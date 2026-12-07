#pragma once

namespace looper
{
// Latch paired SDK edges for a track/mode selection key. Callers detect a fresh
// selection from Held() changing false to true; key release does not end capture.
class SelectionKeyLatch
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
    // Start held until the first SDK-debounced release, so a boot-held key or
    // brief release bounce cannot create a fresh selection. The SDK supplies
    // all timing; this latch adds no filter or capture envelope.
    bool held_ = true;
};
} // namespace looper
