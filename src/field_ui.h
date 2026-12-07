#pragma once

#include <cstdint>

namespace daisy
{
class DaisyField;
}

namespace looper
{
struct UiSnapshot;

// Foreground-only rendering. Audio processing publishes UiSnapshot values;
// this adapter owns display layout and the Field's LED/OLED bus operations.
class FieldUi
{
  public:
    explicit FieldUi(daisy::DaisyField& hardware) : hw_(hardware) {}

    void UpdateLeds(const UiSnapshot& state);
    void UpdateOled(const UiSnapshot& state, bool benchmark_enabled);

  private:
    void Text(std::uint8_t y, const char* text);
    void LevelBar(std::uint8_t y, const char* label,
                  std::uint32_t encoded_level);

    daisy::DaisyField& hw_;
};
}
