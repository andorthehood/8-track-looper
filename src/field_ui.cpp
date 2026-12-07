#include "field_ui.h"

#include "config.h"
#include "field_mapping.h"
#include "led_profile.h"
#include "ui_mailbox.h"

#include "daisy_field.h"

#include <cmath>
#include <cstdio>

namespace looper
{
void FieldUi::UpdateLeds(const UiSnapshot& state)
{
    const auto weights = LedWeights(state.position, state.length_frames);
    hw_.led_driver.SetAllTo(0.0f);
    for(std::size_t i = 0; i < weights.size(); ++i)
        hw_.led_driver.SetLedRaw(field_mapping::kLedPath[i],
                               LedPwm(weights[i]));
    for(std::size_t track = 0; track < config::kTrackCount; ++track)
        hw_.led_driver.SetLedRaw(field_mapping::kPotLeds[track],
                               state.track_pwm[track]);
    hw_.led_driver.SwapBuffersAndTransmit();
}

void FieldUi::Text(std::uint8_t y, const char* text)
{
    hw_.display.SetCursor(0, y);
    hw_.display.WriteString(text, Font_6x8, true);
}

void FieldUi::LevelBar(std::uint8_t y, const char* label,
                      std::uint32_t encoded_level)
{
    Text(y + 1, label);
    const float peak = static_cast<float>(encoded_level) / 65535.0f;
    float fill = 0.0f;
    if(peak > 0.0f)
        fill = (20.0f * std::log10(peak) - config::kIoMeterFloorDb)
               / -config::kIoMeterFloorDb;
    fill = fill < 0.0f ? 0.0f : (fill > 1.0f ? 1.0f : fill);
    const auto width = static_cast<std::uint8_t>(fill * 84.0f + 0.5f);
    hw_.display.DrawRect(42, y, 127, y + 9, true, false);
    if(width != 0)
        hw_.display.DrawRect(43, y + 1, 42 + width, y + 8, true, true);
}

void FieldUi::UpdateOled(const UiSnapshot& state, bool benchmark_enabled)
{
    char line[24];
    hw_.display.Fill(false);
    const auto seconds = static_cast<unsigned long>(
        state.length_frames / config::kSampleRate);
    std::snprintf(line, sizeof(line), "%lus UNARMED", seconds);
    for(unsigned track = 0; track < config::kTrackCount; ++track)
    {
        const auto mode = (state.armed_mode_bits >> (track * 2)) & 3u;
        if(mode != 0)
        {
            std::snprintf(line, sizeof(line), "%lus ARM %u%c", seconds, track + 1,
                          mode == 1 ? 'W' : 'D');
            break;
        }
    }
    Text(0, line);
    if(state.flags & 1u)
    {
        hw_.display.SetCursor(104, 0);
        hw_.display.WriteString("CLIP", Font_6x8, true);
    }
    if(benchmark_enabled)
    {
        hw_.display.SetCursor(72, 0);
        hw_.display.WriteString("TEST", Font_6x8, true);
    }
    else if(state.flags & 2u)
    {
        hw_.display.SetCursor(72, 0);
        hw_.display.WriteString((state.flags & 4u) ? "WAIT" : "GATE", Font_6x8, true);
    }
    Text(12, "1 2 3 4 5 6 7 8");
    for(unsigned track = 0; track < config::kTrackCount; ++track)
    {
        const auto mode = (state.mode_bits >> (track * 2)) & 3u;
        line[track * 2] = mode == 1 ? 'W' : mode == 2 ? 'D' : '-';
        line[track * 2 + 1] = ' ';
    }
    line[16] = '\0';
    Text(22, line);
    LevelBar(36, "REC IN", state.recording_level);
    LevelBar(52, "LOOPS", state.loop_mix_level);
    hw_.display.Update();
}
}
