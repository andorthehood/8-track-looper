#include "ui_schedule.h"

#include <cstdint>
#include <iostream>
#include <limits>
#include <stdexcept>

namespace
{
void Check(bool condition, const char* message)
{
    if(!condition)
        throw std::runtime_error(message);
}

void ForegroundCadenceAndCombinedDeadlines()
{
    looper::ForegroundUiSchedule schedule(1000);
    Check(!schedule.Poll(1000).Any(), "startup must retain the existing deferred refresh");
    Check(!schedule.Poll(1004).Any(), "LED deadline must not fire early");
    auto due = schedule.Poll(1005);
    Check(due.leds && !due.oled, "5 ms must refresh only LEDs");
    Check(!schedule.Poll(1005).Any(), "one instant must not render twice");
    for(std::uint32_t now = 1010; now < 1050; now += 5)
    {
        due = schedule.Poll(now);
        Check(due.leds && !due.oled, "LED cadence must remain 200 Hz");
    }
    due = schedule.Poll(1050);
    Check(due.leds && due.oled, "50 ms must share one read for both due displays");
    Check(!schedule.Poll(1051).Any(), "OLED rendering must not retrigger immediately");
}

void ForegroundDoesNotCatchUpMissedFrames()
{
    looper::ForegroundUiSchedule schedule(0);
    auto due = schedule.Poll(113);
    Check(due.leds && due.oled, "late foreground work must refresh both displays once");
    Check(!schedule.Poll(113).Any(), "late work must not create a catch-up backlog");
    Check(!schedule.Poll(117).Any(), "reschedule from the actual render time");
    due = schedule.Poll(118);
    Check(due.leds && !due.oled, "LED next deadline must be five ms after late refresh");
    due = schedule.Poll(163);
    Check(due.leds && due.oled, "OLED next deadline must be fifty ms after late refresh");
}

void ForegroundHandlesMillisecondWrap()
{
    const auto start = std::numeric_limits<std::uint32_t>::max() - 2;
    looper::ForegroundUiSchedule schedule(start);
    Check(!schedule.Poll(1).Any(), "four ms across wrap is still before LED deadline");
    auto due = schedule.Poll(2);
    Check(due.leds && !due.oled, "five ms across wrap must refresh LEDs");
    due = schedule.Poll(47);
    Check(due.leds && due.oled, "fifty ms across wrap must refresh both displays");
    Check(!schedule.Poll(48).Any(), "wrap must not leave the deadlines perpetually due");
}

void PublicationStartsImmediatelyThenUsesAudioCadence()
{
    looper::UiPublicationSchedule schedule;
    std::uint32_t publications = 0;
    for(std::uint32_t block = 1; block <= 100; ++block)
    {
        const bool actual = schedule.ShouldPublish(4 * looper::config::kSampleRate);
        const bool expected = block == 1 || block % 5 == 0;
        Check(actual == expected, "publish first block plus the regular 200 Hz grid");
        publications += actual ? 1u : 0u;
    }
    Check(publications == 21, "100 blocks need twenty periodic snapshots plus startup");
}

void LengthChangesPublishImmediatelyWithoutShiftingCadence()
{
    looper::UiPublicationSchedule schedule;
    Check(schedule.ShouldPublish(48000), "first length must publish immediately");
    Check(schedule.ShouldPublish(96000), "actual length change must publish off cadence");
    Check(!schedule.ShouldPublish(96000), "unchanged length must not force another snapshot");
    Check(!schedule.ShouldPublish(96000), "unchanged length must retain the normal interval");
    Check(schedule.ShouldPublish(96000), "length event must not postpone regular block five");
    Check(schedule.ShouldPublish(144000), "consecutive real reset events must remain immediate");
    Check(!schedule.ShouldPublish(144000), "the latest unchanged length must not force work");
}

void FractionalPublicationCadenceDoesNotDrift()
{
    looper::UiPublicationSchedule schedule(100, 3, 7);
    std::uint32_t publications = 0;
    for(unsigned block = 0; block < 1000; ++block)
        publications += schedule.ShouldPublish(100) ? 1u : 0u;
    // 1,000 blocks are 30 seconds: 210 regular publications plus startup.
    Check(publications == 211, "fractional cadence must retain the requested average rate");
}
}

int main()
{
    try
    {
        ForegroundCadenceAndCombinedDeadlines();
        ForegroundDoesNotCatchUpMissedFrames();
        ForegroundHandlesMillisecondWrap();
        PublicationStartsImmediatelyThenUsesAudioCadence();
        LengthChangesPublishImmediatelyWithoutShiftingCadence();
        FractionalPublicationCadenceDoesNotDrift();
        std::cout << "6/6 UI schedule checks passed\n";
        return 0;
    }
    catch(const std::exception& error)
    {
        std::cerr << "FAIL UI schedule: " << error.what() << '\n';
        return 1;
    }
}
