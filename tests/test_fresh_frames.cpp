#include "engine.h"

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <vector>

namespace
{
void Require(bool condition, const char* message)
{
    if(!condition)
    {
        std::fprintf(stderr, "FAIL %s\n", message);
        std::exit(1);
    }
}

std::uint32_t Bits(float value)
{
    std::uint32_t result;
    std::memcpy(&result, &value, sizeof(result));
    return result;
}

struct FreshFixture
{
    static constexpr std::uint32_t sample_rate = 1000;
    std::vector<float> memory;
    looper::Engine engine;
    looper::Controls controls;

    FreshFixture()
        : memory(sample_rate * looper::config::kMaxLengthSeconds
                     * looper::config::kTrackCount,
                 std::numeric_limits<float>::quiet_NaN()),
          engine(memory.data(), sample_rate * looper::config::kMaxLengthSeconds,
                 looper::EngineSettings{sample_rate, 1})
    {
        controls.pots.fill(1.0f);
        engine.BeginBlock(controls); // Observe every effective request released.
        controls.overwrite[0] = true;
        controls.overdub[1] = true;
        controls.overwrite[2] = controls.overdub[2] = true;
        engine.BeginBlock(controls);
    }
};

void FreshModesKeepTheirStorageEquations()
{
    FreshFixture fixture;
    const float output = fixture.engine.Process(-0.0f, 0.0f);
    Require(std::isfinite(output), "fresh output excludes stale NaNs");
    Require(Bits(fixture.memory[0]) == Bits(-0.0f), "overwrite keeps captured negative zero");
    Require(Bits(fixture.memory[1]) == Bits(0.0f + -0.0f), "overdub computes old plus input");
    Require(Bits(fixture.memory[2]) == Bits(-0.0f), "overwrite wins the same-track conflict");
    for(std::size_t track = 3; track < looper::config::kTrackCount; ++track)
        Require(Bits(fixture.memory[track]) == Bits(0.0f), "fresh playback stores positive zero");
    for(std::size_t track = 0; track < looper::config::kTrackCount; ++track)
    {
        Require(std::isnan(fixture.memory[looper::config::kTrackCount + track]),
                "initialization does not touch the next frame");
        Require(fixture.engine.ReadSample(1, track) == 0.0f,
                "uninitialized reads remain logically silent");
    }
    const auto state = fixture.engine.GetState();
    Require(state.initialized_frames == 1 && state.position == 1,
            "all tracks become valid together at the next frontier");
    Require(fixture.engine.LoopMix() == 0.0f, "fresh capture is absent from loop monitoring");
    for(float level : state.playback_levels)
        Require(level == 0.0f, "fresh capture is absent from track playback meters");
}

void FreshRecordingSurvivesItsFirstWrap()
{
    FreshFixture fixture;
    for(std::uint32_t frame = 0; frame < FreshFixture::sample_rate; ++frame)
    {
        const float input = frame & 1u ? -0.25f : 0.5f;
        Require(std::isfinite(fixture.engine.Process(input, 0.25f)),
                "mixed first-lap modes never monitor stale storage");
        const auto offset = frame * looper::config::kTrackCount;
        Require(fixture.memory[offset] == input, "fresh overwrite stores the captured sample");
        Require(fixture.memory[offset + 1] == input, "fresh overdub starts from logical silence");
        Require(fixture.memory[offset + 2] == input, "fresh conflict uses overwrite");
        for(std::size_t track = 3; track < looper::config::kTrackCount; ++track)
            Require(fixture.memory[offset + track] == 0.0f, "all fresh playback tracks initialize");
    }
    fixture.controls.overwrite.fill(false);
    fixture.controls.overdub.fill(false);
    fixture.engine.BeginBlock(fixture.controls);
    fixture.engine.Process(0.0f, 0.0f);
    Require(fixture.engine.GetState().initialized_frames == FreshFixture::sample_rate,
            "first lap completes the validity frontier");
    Require(fixture.memory[0] == 0.5f && fixture.memory[1] == 0.5f && fixture.memory[2] == 0.5f,
            "recorded samples survive playback after wrap");
}
}

int main()
{
    FreshModesKeepTheirStorageEquations();
    std::puts("PASS fresh-frame storage equations and stale-memory isolation");
    FreshRecordingSurvivesItsFirstWrap();
    std::puts("PASS mixed-mode first-lap recordings survive wrap");
    return 0;
}
