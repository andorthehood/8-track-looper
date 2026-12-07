#pragma once

#include "control_mapping.h"
#include "daisy_field.h"

#include <array>
#include <cstddef>

namespace looper
{
namespace field_mapping
{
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
