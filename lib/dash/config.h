#pragma once
// What the phone page does not change. Stops, the place for the weather, calendars, alerts and update times are in
// settings.cpp.

#include "version.h"

namespace dash {

// Transitous asks every program to say what it is and where its makers can be reached. Change this in your own version.
inline constexpr const char* kTransitAgent = "doorink/" DOORINK_VERSION " (https://github.com/hersh-gupta/doorink)";
inline constexpr int kMaxId = 160;  // the longest stop or line id that is kept

// The busy hours that can be switched on, on weekdays.
inline constexpr int kMorningStart = 7, kMorningEnd = 10, kEveningStart = 16, kEveningEnd = 19;
inline constexpr int kMinLines = 2, kMaxLines = 3;
inline constexpr int kCalendarDays = 15;      // how far ahead to keep events
inline constexpr int kMaxCalendars = 4;
inline constexpr int kNightMinutes = 120;  // weather only
inline constexpr int kLowBatteryPercent = 5;

// -DDOORINK_UPSIDE_DOWN=1 turns the picture around.
#ifndef DOORINK_UPSIDE_DOWN
#define DOORINK_UPSIDE_DOWN 0
#endif
inline constexpr bool kUpsideDown = DOORINK_UPSIDE_DOWN;

}  // namespace dash
