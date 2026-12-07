#include "benchmark_workload.h"

#include <array>
#include <cstdint>
#include <iostream>
#include <stdexcept>

namespace
{
void Check(bool condition)
{
    if(!condition)
        throw std::runtime_error("benchmark workload contract failed");
}
}

int main()
{
    try
    {
        struct Case { std::uint32_t block; std::uint32_t phase; };
        const std::array<Case, 9> cases{{
            {0, 0}, {99, 0}, {100, 1}, {30099, 1}, {30100, 2},
            {35099, 2}, {35100, 3}, {40099, 3}, {40100, 4},
        }};
        for(const auto& item : cases)
        {
            looper::Controls controls;
            controls.length_up_pressed = true;
            Check(looper::BenchmarkWorkload::Apply(controls, item.block) == item.phase);
            for(std::size_t track = 0; track < looper::config::kTrackCount; ++track)
            {
                Check(controls.pots[track] == 1.0f);
                Check(controls.overwrite[track] == (item.phase == 3));
                Check(controls.overdub[track] == (item.phase == 1 || item.phase == 4));
            }
            Check(!controls.length_up_pressed && !controls.length_down_pressed);
        }
        std::cout << "PASS complete stress-workload phase boundaries\n";
        for(std::uint32_t block = 0; block < 4; ++block)
            for(std::size_t frame = 0; frame < looper::config::kBlockSize; ++frame)
            {
                const auto input = looper::BenchmarkWorkload::Input(
                    block, looper::config::kBlockSize, frame);
                const float expected = ((block * looper::config::kBlockSize + frame) & 32u)
                                           ? 0.1f : -0.1f;
                Check(input.recording == expected);
                Check(input.passthrough == -expected * 0.5f);
            }
        std::cout << "PASS deterministic benchmark input across block boundaries\n"
                  << "2/2 benchmark-workload checks passed\n";
    }
    catch(const std::exception& error)
    {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
