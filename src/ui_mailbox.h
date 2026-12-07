#pragma once

#include "config.h"

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>

namespace looper
{
struct UiSnapshot
{
    std::uint32_t position = 0;
    std::uint32_t length_frames = 1;
    std::uint32_t mode_bits = 0;
    std::uint32_t flags = 0; // bit 0: clip hold; bit 1: gate high; bit 2: release gate
    std::array<std::uint32_t, config::kTrackCount> track_pwm{};
    std::uint32_t recording_level = 0; // 0..65535 represents 0..1 digital peak
    std::uint32_t loop_mix_level = 0;
    std::uint32_t armed_mode_bits = 0; // One pending selection, same encoding as mode_bits.
};

// Single interrupt writer, foreground reader. Every payload word is atomic:
// unlike a volatile/plain-data seqlock, an interrupted read is not a C++ data
// race. Sequential consistency orders the odd/even sequence around the payload.
// The writer never waits; a busy reader keeps its previous display snapshot.
class UiMailbox
{
  public:
    UiMailbox()
    {
        for(auto& word : words_)
            word.store(0, std::memory_order_relaxed);
    }

    void Publish(const UiSnapshot& snapshot)
    {
        std::array<std::uint32_t, 7 + config::kTrackCount> values{};
        values[0] = snapshot.position;
        values[1] = snapshot.length_frames;
        values[2] = snapshot.mode_bits;
        values[3] = snapshot.flags;
        for(std::size_t track = 0; track < config::kTrackCount; ++track)
            values[4 + track] = snapshot.track_pwm[track];
        values[4 + config::kTrackCount] = snapshot.recording_level;
        values[5 + config::kTrackCount] = snapshot.loop_mix_level;
        values[6 + config::kTrackCount] = snapshot.armed_mode_bits;
        sequence_.store(++writer_sequence_, std::memory_order_seq_cst);
        for(std::size_t i = 0; i < values.size(); ++i)
            words_[i].store(values[i], std::memory_order_seq_cst);
        sequence_.store(++writer_sequence_, std::memory_order_seq_cst);
    }

    bool Read(UiSnapshot& snapshot) const
    {
        for(unsigned attempt = 0; attempt < 3; ++attempt)
        {
            const auto before = sequence_.load(std::memory_order_seq_cst);
            if(before & 1u)
                continue;
            std::array<std::uint32_t, 7 + config::kTrackCount> values{};
            for(std::size_t i = 0; i < values.size(); ++i)
                values[i] = words_[i].load(std::memory_order_seq_cst);
            if(before != sequence_.load(std::memory_order_seq_cst))
                continue;
            snapshot.position = values[0];
            snapshot.length_frames = values[1];
            snapshot.mode_bits = values[2];
            snapshot.flags = values[3];
            for(std::size_t track = 0; track < config::kTrackCount; ++track)
                snapshot.track_pwm[track] = values[4 + track];
            snapshot.recording_level = values[4 + config::kTrackCount];
            snapshot.loop_mix_level = values[5 + config::kTrackCount];
            snapshot.armed_mode_bits = values[6 + config::kTrackCount];
            return true;
        }
        return false;
    }

  private:
    static_assert(ATOMIC_INT_LOCK_FREE == 2, "UI publication requires lock-free 32-bit atomics");
    static_assert(sizeof(unsigned int) == sizeof(std::uint32_t), "Recheck atomic word type");
    std::atomic<std::uint32_t> sequence_{0};
    std::array<std::atomic<std::uint32_t>, 7 + config::kTrackCount> words_;
    std::uint32_t writer_sequence_ = 0;
};
}
