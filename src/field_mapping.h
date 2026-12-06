#pragma once

#include "daisy_field.h"

#include <array>
#include <cstddef>

namespace looper
{
namespace field_mapping
{
// KeyboardState indices follow the physical rows left to right: A1..A8 are
// 0..7, B1..B8 are 8..15. This is the mapping used by the official Field
// sampler example (lower-row playback i, upper-row recording i + 8):
// https://github.com/daisyaudio/DaisyExamples/blob/master/field/sampler/sampler.cpp
// The Field databrief labels the upper row B and the lower row A.
// Verify the physical columns and active-low switches on the actual device.
constexpr std::array<std::size_t, 8> kOverwriteKeys{{8, 9, 10, 11, 12, 13, 14, 15}};
constexpr std::array<std::size_t, 8> kOverdubKeys{{0, 1, 2, 3, 4, 5, 6, 7}};

// Per-track playback activity uses the LED above the corresponding pot.
constexpr std::array<std::size_t, 8> kPotLeds{{
    daisy::DaisyField::LED_KNOB_1,
    daisy::DaisyField::LED_KNOB_2,
    daisy::DaisyField::LED_KNOB_3,
    daisy::DaisyField::LED_KNOB_4,
    daisy::DaisyField::LED_KNOB_5,
    daisy::DaisyField::LED_KNOB_6,
    daisy::DaisyField::LED_KNOB_7,
    daisy::DaisyField::LED_KNOB_8,
}};

// LED channels are deliberately a separate mapping from keyboard indices.
// Walk clockwise from the upper-left key: B1..B8, then A8..A1.
constexpr std::array<std::size_t, 16> kLedPath{{
    daisy::DaisyField::LED_KEY_B1,
    daisy::DaisyField::LED_KEY_B2,
    daisy::DaisyField::LED_KEY_B3,
    daisy::DaisyField::LED_KEY_B4,
    daisy::DaisyField::LED_KEY_B5,
    daisy::DaisyField::LED_KEY_B6,
    daisy::DaisyField::LED_KEY_B7,
    daisy::DaisyField::LED_KEY_B8,
    daisy::DaisyField::LED_KEY_A8,
    daisy::DaisyField::LED_KEY_A7,
    daisy::DaisyField::LED_KEY_A6,
    daisy::DaisyField::LED_KEY_A5,
    daisy::DaisyField::LED_KEY_A4,
    daisy::DaisyField::LED_KEY_A3,
    daisy::DaisyField::LED_KEY_A2,
    daisy::DaisyField::LED_KEY_A1,
}};
}
}
