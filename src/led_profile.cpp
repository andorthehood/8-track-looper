#include "led_profile.h"

#include <cmath>

namespace looper
{
std::array<float, 16> LedWeights(std::uint32_t position,
                                 std::uint32_t length_frames)
{
    std::array<float, 16> weights{};
    if(length_frames == 0)
        return weights;

    const double phase = 16.0 * static_cast<double>(position % length_frames)
                         / static_cast<double>(length_frames);
    const int center = static_cast<int>(std::floor(phase + 0.5));
    const double distance = phase - static_cast<double>(center);
    const auto wrap = [](int index) {
        // center is 0..16, so adding 16 makes every neighbour nonnegative.
        return static_cast<std::size_t>((index + 16) % 16);
    };

    weights[wrap(center - 1)]
        = static_cast<float>(0.5 * (0.5 - distance) * (0.5 - distance));
    weights[wrap(center)] = static_cast<float>(0.75 - distance * distance);
    weights[wrap(center + 1)]
        = static_cast<float>(0.5 * (0.5 + distance) * (0.5 + distance));
    return weights;
}

std::uint16_t LedPwm(float weight)
{
    if(!(weight > 0.0f))
        return 0;
    if(weight >= 1.0f)
        return 4095;
    return static_cast<std::uint16_t>(weight * 4095.0f + 0.5f);
}
}
