#pragma once
// What the phone page does not change. Stops, calendars, alerts and update times are in settings.cpp.

namespace dash {

// Weather for downtown Boston.
inline constexpr const char* kLatitude = "42.36";
inline constexpr const char* kLongitude = "-71.06";
inline constexpr const char* kTimeZone = "EST5EDT,M3.2.0,M11.1.0";

// The busy hours that can be switched on, on weekdays.
inline constexpr int kMorningStart = 7, kMorningEnd = 10, kEveningStart = 16, kEveningEnd = 19;
inline constexpr int kMinLines = 2, kMaxLines = 3;
inline constexpr int kCalendarDays = 15;      // how far ahead to keep events
inline constexpr int kMaxCalendars = 4;
inline constexpr int kNightMinutes = 120;  // weather only
inline constexpr int kLowBatteryPercent = 5;

inline constexpr bool kUpsideDown = false;  // true turns the picture around

}  // namespace dash
