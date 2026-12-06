#pragma once

#include <array>
#include <cstdint>

namespace looper
{
// Logical perimeter brightness, independent of the hardware output mapping.
// A zero-length inactive timeline returns an unlit display.
std::array<float, 16> LedWeights(std::uint32_t position,
                                 std::uint32_t length_frames);

// Direct 12-bit PWM preserves the blend without the SDK's additional gamma
// curve. Clamp to [0, 1] and round to the nearest supported PWM count.
std::uint16_t LedPwm(float weight);
}
