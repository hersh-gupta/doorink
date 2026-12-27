#include <ArduinoJson.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "util.h"

namespace dash {

struct tm localTime(time_t t) {
  struct tm r{};
#ifdef _WIN32
  localtime_s(&r, &t);
#else
  localtime_r(&t, &r);
#endif
  return r;
}

time_t midnight(time_t now, int daysAhead) {
  struct tm t = localTime(now);
  t.tm_mday += daysAhead;
  t.tm_hour = t.tm_min = t.tm_sec = 0, t.tm_isdst = -1;
  return mktime(&t);
}

void sortByTime(std::vector<Departure>& v) {
  std::sort(v.begin(), v.end(), [](const Departure& a, const Departure& b) { return a.at < b.at; });
}

std::string coordinate(int hundredths) {
  char s[12];
  snprintf(s, sizeof s, "%s%d.%02d", hundredths < 0 ? "-" : "", std::abs(hundredths) / 100, std::abs(hundredths) % 100);
  return s;
}

std::string clockFace(int hour, int minute) {
  char b[8];
  snprintf(b, sizeof b, "%d:%02d", settings.clock24 ? hour % 24 : (hour + 11) % 12 + 1, minute);
  return b;
}

// A delay of unknown length counts as a long one while it is news. Some agencies leave such notices up for weeks.
static bool isBig(const Alert& a, time_t now) {
  return a.effect == "SUSPENSION" || a.effect == "NO_SERVICE" || a.effect == "SHUTTLE" || a.effect == "SEVERE_DELAY" ||
         (a.effect == "DELAY" && (a.severity >= 6 || (!a.severity && now - a.start < 12 * 3600)));
}

time_t parseTime(const char* s) {
  int y, mo, d, h, mi, sec, oh = 0, om = 0;
  char sign = '+';
  if (!s) return 0;
  const int n = sscanf(s, "%4d-%2d-%2dT%2d:%2d:%2d%c%2d:%2d", &y, &mo, &d, &h, &mi, &sec, &sign, &oh, &om);
  if (n != 9 && !(n == 7 && sign == 'Z')) return 0;
  // Days since 1970, Howard Hinnant's method.
  y -= mo <= 2;
  const int era = y / 400, yoe = y - era * 400;
  const int doy = (153 * (mo + (mo > 2 ? -3 : 9)) + 2) / 5 + d - 1;
  const int64_t days = era * 146097LL + yoe * 365 + yoe / 4 - yoe / 100 + doy - 719468;
  const int offset = (oh * 60 + om) * (sign == '-' ? -60 : 60);
  return static_cast<time_t>(days * 86400 + h * 3600 + mi * 60 + sec - offset);
}

bool parseWeather(const std::string& json, Weather& out) {
  JsonDocument doc;
  if (deserializeJson(doc, json.data(), json.size())) return false;
  const JsonObject c = doc["current"], d = doc["daily"];
  if (!c["temperature_2m"].is<float>() || !d["time"].is<JsonArray>()) return false;
  Weather w;
  w.temp = lroundf(c["temperature_2m"].as<float>());
  w.feels = lroundf(c["apparent_temperature"].as<float>());
  w.code = c["weather_code"] | 0;
  w.isDay = (c["is_day"] | 1) != 0;
  for (size_t i = 0; i < d["time"].size(); i++) {
    w.days.push_back({static_cast<time_t>(d["time"][i].as<long long>()), d["weather_code"][i] | 0,
                      static_cast<int>(lroundf(d["temperature_2m_max"][i].as<float>())),
                      static_cast<int>(lroundf(d["temperature_2m_min"][i].as<float>()))});
  }
  out = w;
  return true;
}

std::string weatherUrl() {
  std::string zone = settings.place.zone;
  for (size_t p = 0; (p = zone.find('/', p)) != std::string::npos; p += 3) zone.replace(p, 1, "%2F");
  return "https://api.open-meteo.com/v1/forecast?latitude=" + coordinate(settings.place.latitude) + "&longitude=" + coordinate(settings.place.longitude) +
         "&current=temperature_2m,apparent_temperature,weather_code,is_day"
         "&daily=weather_code,temperature_2m_max,temperature_2m_min&forecast_days=5"
         "&timeformat=unixtime&timezone=" + zone + (settings.fahrenheit ? "&temperature_unit=fahrenheit" : "");
}

bool has(const std::vector<std::string>& v, const std::string& s) { return std::find(v.begin(), v.end(), s) != v.end(); }
bool has(const std::vector<Departure>& v, const std::string& trip) {
  return std::any_of(v.begin(), v.end(), [&](const Departure& d) { return d.trip == trip; });
}

bool fillsGaps(const LineConfig& l) { return l.mode != "SUBWAY" && l.mode != "TRAM"; }

std::vector<ToGo> minutesToGo(const Model& m, int line) {
  std::vector<ToGo> r;
  const Departures& d = m.lines[line];
  if (!m.now || !d.fetched || m.now - d.fetched > 25 * 60) return r;
  const auto add = [&](const Departure& t, bool scheduled) {
    const long s = static_cast<long>(t.at - m.now);
    if (s >= settings.lines[line].walkMinutes * 60L) r.push_back({static_cast<int>(s / 60), scheduled});
  };
  for (const Departure& t : d.times) add(t, false);
  const time_t after = !d.times.empty() && !fillsGaps(settings.lines[line]) ? d.times.back().at : 0;
  // The timetable knows nothing of a suspension: do not promise trains that are not running.
  const bool silent = d.times.empty() && (d.seenLive || settings.lines[line].live);
  for (const Alert& a : m.alerts)
    if ((a.stops & 1 << line || (silent && a.lines & 1 << line)) && (a.effect == "SUSPENSION" || a.effect == "NO_SERVICE" || a.effect == "SHUTTLE")) return r;
  for (const Departure& t : d.timetable)
    if (!has(d.times, t.trip) && !has(d.canceled, t.trip) && !has(d.gone, t.trip) && t.at > after) add(t, true);
  std::stable_sort(r.begin(), r.end(), [](const ToGo& a, const ToGo& b) { return a.minutes < b.minutes; });
  return r;
}

bool isNight(time_t now) {
  if (!now) return false;
  const int h = localTime(now).tm_hour;
  const int start = settings.nightStart, end = settings.nightEnd;
  return start > end ? h >= start || h < end : h >= start && h < end;
}

int transitInterval(time_t now) {
  const struct tm t = localTime(now);
  const bool busy = t.tm_wday >= 1 && t.tm_wday <= 5 &&
                    ((settings.mornings && t.tm_hour >= kMorningStart && t.tm_hour < kMorningEnd) ||
                     (settings.evenings && t.tm_hour >= kEveningStart && t.tm_hour < kEveningEnd));
  return busy ? std::min(settings.busyMinutes, settings.transitMinutes) : settings.transitMinutes;
}

int retryMinutes(int failures, int usual) { return std::min(1 << std::clamp(failures - 1, 0, 4), usual); }

int lightPercent(bool night, const LightButton& button) { return button.on ? settings.buttonLight : night ? settings.nightLight : 0; }

int troubleLine(const Model& m, const Alert** alert) {
  if (!m.now || !m.alertsFetched || m.now - m.alertsFetched > 25 * 60) return -1;
  for (int i = 0; i < 2; i++) {
    if (!settings.lines[i].alerts) continue;
    for (const Alert& a : m.alerts) {
      if (!isBig(a, m.now) || !(a.lines & 1 << i)) continue;
      // Trouble elsewhere on the line takes over only once it stops the live trains here.
      // Judged on the fetched data, not the countdown, so the screen does not flip back and forth as trains pass.
      // Where there never are live times, that says nothing.
      const Departures& d = m.lines[i];
      const bool live = !d.times.empty() || !(d.seenLive || settings.lines[i].live);
      if (a.effect != "DELAY" && !(a.stops & 1 << i) && live) continue;
      if (alert) *alert = &a;
      return i;
    }
  }
  return -1;
}

std::string alertTitle(const Alert& a, const LineConfig& l) {
  if (a.effect == "SEVERE_DELAY") return "Severe delays";
  if (a.effect == "DELAY") {
    if (!a.severity) return "Delays";  // how long is not said
    // The MBTA's severity scale for delays.
    static const char* const length[] = {"10 min", "15 min", "20 min", "25 min", "30 min", "30+ min", "1 hour+"};
    return a.severity < 3 ? "Minor delays" : std::string("Delays ") + length[std::min(a.severity, 9) - 3];
  }
  if (a.effect == "SUSPENSION" || a.effect == "NO_SERVICE") return l.kind == "bus" ? "No buses" : l.kind == "ferry" ? "No ferries" : "No trains";
  if (a.effect == "SHUTTLE") return "Shuttle buses";
  if (a.effect == "DETOUR") return "Detour";
  if (a.effect == "SNOW_ROUTE") return "Snow route";
  if (a.effect == "SCHEDULE_CHANGE") return "Schedule change";
  if (a.effect == "CANCELLATION") return "Cancellations";
  if (a.effect == "ELEVATOR_CLOSURE") return "Elevator out";
  if (a.effect == "ESCALATOR_CLOSURE") return "Escalator out";
  if (a.effect == "ACCESSIBILITY_ISSUE") return "Accessibility";
  if (a.effect == "STOP_CLOSURE" || a.effect == "STATION_CLOSURE") return "Stop closed";
  if (a.effect == "STOP_MOVE" || a.effect == "STOP_MOVED") return "Stop moved";
  return "Service change";
}

std::string alertDetail(const Alert& a) {
  const std::string& h = a.header;
  const auto upTo = [&](size_t from, std::initializer_list<const char*> ends) {
    size_t end = h.size();
    for (const char* e : ends) end = std::min(end, h.find(e, from));
    std::string s = h.substr(from, end - from);
    if (!s.empty() && s[0] >= 'a' && s[0] <= 'z') s[0] -= 32;
    return s;
  };
  const auto sentence = [&](size_t from) {
    std::string s = upTo(from, {". ", ".\n"});
    if (!s.empty() && s.back() == '.') s.pop_back();
    return s;
  };
  size_t p;
  if (a.effect == "ELEVATOR_CLOSURE" || a.effect == "ESCALATOR_CLOSURE")
    return (p = h.find('(')) != std::string::npos ? upTo(p + 1, {")"}) : sentence(0);  // "Platform to paid lobby"
  if (a.effect != "DELAY" && (p = h.find("between ")) != std::string::npos) {
    const std::string first = upTo(p + 8, {" and ", " & "});
    p += 8 + first.size();
    if (p < h.size()) return first + " to " + upTo(p + (h[p + 1] == '&' ? 3 : 5), {" due", " on ", " until", ".", ",", " while", " from"});
  }
  if ((p = h.find("due to ")) != std::string::npos) {
    p += 7;
    for (const char* article : {"a ", "an ", "the "})
      if (!h.compare(p, strlen(article), article)) { p += strlen(article); break; }
    return sentence(p);
  }
  p = h.find(": ");
  return sentence(p == std::string::npos || p > 30 ? 0 : p + 2);  // without "Orange Line: "
}

}  // namespace dash
