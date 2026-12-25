#include <ArduinoJson.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

#include "dash.h"

namespace dash {
namespace {

constexpr const char* kMbta = "https://api-v3.mbta.com";

bool parse(const std::string& json, JsonDocument& doc) {
  return !deserializeJson(doc, json.data(), json.size()) && doc["data"].is<JsonArray>();
}

struct tm local(time_t t) {
  struct tm r{};
#ifdef _WIN32
  localtime_s(&r, &t);
#else
  localtime_r(&t, &r);
#endif
  return r;
}

time_t midnight(time_t now, int daysAhead) {
  struct tm t = local(now);
  t.tm_mday += daysAhead;
  t.tm_hour = t.tm_min = t.tm_sec = 0, t.tm_isdst = -1;
  return mktime(&t);
}

std::string routes() {
  std::string r;
  for (const LineConfig& l : settings.lines) r += (r.empty() ? "" : ",") + l.route;
  return r;
}

constexpr const char* kAlertFields = "&fields%5Balert%5D=header,effect,severity,active_period,informed_entity";

bool isBig(const Alert& a) {
  return a.effect == "SUSPENSION" || a.effect == "NO_SERVICE" || a.effect == "SHUTTLE" ||
         (a.effect == "DELAY" && a.severity >= 6);
}

}  // namespace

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

bool parsePredictions(const std::string& json, Departures& out) {
  JsonDocument doc;
  if (!parse(json, doc)) return false;
  Departures d;
  for (JsonObject p : doc["data"].as<JsonArray>()) {
    const JsonObject a = p["attributes"];
    const char* relation = a["schedule_relationship"] | "";
    if (!strcmp(relation, "SKIPPED") || !strcmp(relation, "CANCELLED")) {
      d.canceled.push_back(p["relationships"]["trip"]["data"]["id"] | "");
      continue;
    }
    // A stop with no departure time is the end of that trip: nobody can board there.
    if (const time_t t = parseTime(a["departure_time"] | "")) d.times.push_back(t);
  }
  std::sort(d.times.begin(), d.times.end());
  out = d;
  return true;
}

bool parseSchedules(const std::string& json, Departures& out) {
  JsonDocument doc;
  if (!parse(json, doc)) return false;
  out.times.clear();
  for (JsonObject p : doc["data"].as<JsonArray>()) {
    const std::string trip = p["relationships"]["trip"]["data"]["id"] | "";
    if (std::find(out.canceled.begin(), out.canceled.end(), trip) != out.canceled.end()) continue;
    if (const time_t t = parseTime(p["attributes"]["departure_time"] | "")) out.times.push_back(t);
  }
  std::sort(out.times.begin(), out.times.end());
  out.scheduled = true;
  return true;
}

bool parseAlerts(const std::string& json, time_t now, std::vector<Alert>& out, int daysAhead) {
  JsonDocument doc;
  if (!parse(json, doc)) return false;
  std::vector<Alert> found;
  const time_t horizon = daysAhead ? midnight(now, daysAhead) : 0;
  for (JsonObject item : doc["data"].as<JsonArray>()) {
    const JsonObject j = item["attributes"];
    Alert a;
    bool active = false;
    time_t next = 0;
    for (JsonObject p : j["active_period"].as<JsonArray>()) {
      const time_t start = parseTime(p["start"] | ""), end = parseTime(p["end"] | "");
      if (start <= now && (!end || now < end)) active = true, a.start = start;
      if (start > now && start < horizon && (!next || start < next)) next = start;
    }
    if (daysAhead) {
      if (active || !next) continue;
      a.start = next;
    } else if (!active) {
      continue;
    }
    a.effect = j["effect"] | "";
    a.header = j["header"] | "";
    a.severity = j["severity"] | 0;
    for (JsonObject e : j["informed_entity"].as<JsonArray>()) {
      const char* route = e["route"] | "";
      const char* stop = e["stop"] | "";
      for (size_t i = 0; i < settings.lines.size(); i++) {
        const LineConfig& l = settings.lines[i];
        if (route != l.route) continue;
        if (!e["direction_id"].isNull() && e["direction_id"].as<int>() != l.direction) continue;
        if (!e["trip"].isNull()) continue;  // about one trip, not the line
        a.lines |= 1 << i;
        if (!*stop || stop == l.stop) a.stops |= 1 << i;
      }
    }
    if (a.lines) found.push_back(a);
  }
  out = found;
  return true;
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

std::string predictionsUrl(const LineConfig& l) {
  return std::string(kMbta) + "/predictions?filter%5Bstop%5D=" + l.stop + "&filter%5Broute%5D=" + l.route +
         "&filter%5Bdirection_id%5D=" + std::to_string(l.direction) +
         "&sort=departure_time&page%5Blimit%5D=20&fields%5Bprediction%5D=departure_time,schedule_relationship";
}

std::string schedulesUrl(const LineConfig& l, time_t now) {
  // The MBTA's day runs to about 3 AM: 1:30 AM is 25:30 of the day before.
  const time_t shifted = now - 3 * 3600;
  const struct tm day = local(shifted), t = local(now);
  char when[48];
  snprintf(when, sizeof when, "&filter%%5Bdate%%5D=%04d-%02d-%02d", day.tm_year + 1900, day.tm_mon + 1, day.tm_mday);
  char from[40];
  snprintf(from, sizeof from, "&filter%%5Bmin_time%%5D=%02d:%02d", t.tm_hour < 3 ? t.tm_hour + 24 : t.tm_hour, t.tm_min);
  return std::string(kMbta) + "/schedules?filter%5Bstop%5D=" + l.stop + "&filter%5Broute%5D=" + l.route +
         "&filter%5Bdirection_id%5D=" + std::to_string(l.direction) + when + from +
         "&sort=departure_time&page%5Blimit%5D=20&fields%5Bschedule%5D=departure_time";
}

std::string alertsUrl() {
  return std::string(kMbta) + "/alerts?filter%5Broute%5D=" + routes() +
         "&filter%5Bactivity%5D=BOARD,EXIT,RIDE&filter%5Bdatetime%5D=NOW" + kAlertFields;
}

std::string plannedUrl() {
  return std::string(kMbta) + "/alerts?filter%5Broute%5D=" + routes() +
         "&filter%5Bactivity%5D=BOARD,EXIT,RIDE&filter%5Blifecycle%5D=UPCOMING,ONGOING_UPCOMING" + kAlertFields;
}

std::string accessUrl() {
  std::string stops;
  for (const LineConfig& l : settings.lines) stops += (stops.empty() ? "" : ",") + l.stop;
  return std::string(kMbta) + "/alerts?filter%5Bstop%5D=" + stops +
         "&filter%5Bactivity%5D=USING_WHEELCHAIR,USING_ESCALATOR&filter%5Bdatetime%5D=NOW" + kAlertFields;
}

std::string weatherUrl() {
  return std::string("https://api.open-meteo.com/v1/forecast?latitude=") + kLatitude + "&longitude=" + kLongitude +
         "&current=temperature_2m,apparent_temperature,weather_code,is_day"
         "&daily=weather_code,temperature_2m_max,temperature_2m_min&forecast_days=5"
         "&timezone=America%2FNew_York&temperature_unit=fahrenheit&timeformat=unixtime";
}

std::vector<int> minutesToGo(const Model& m, int line) {
  std::vector<int> r;
  const Departures& d = m.lines[line];
  if (!m.now || !d.fetched || m.now - d.fetched > 25 * 60) return r;
  // The timetable knows nothing of a suspension: do not promise trains that are not running.
  if (d.scheduled)
    for (const Alert& a : m.alerts)
      if (a.stops & 1 << line && (a.effect == "SUSPENSION" || a.effect == "NO_SERVICE" || a.effect == "SHUTTLE")) return r;
  for (const time_t t : d.times) {
    const long s = static_cast<long>(t - m.now);
    if (s >= settings.lines[line].walkMinutes * 60L) r.push_back(s / 60);
  }
  return r;
}

bool isNight(time_t now) {
  if (!now) return false;
  const int h = local(now).tm_hour;
  const int start = settings.nightStart, end = settings.nightEnd;
  return start > end ? h >= start || h < end : h >= start && h < end;
}

int transitInterval(time_t now) {
  const struct tm t = local(now);
  const bool busy = t.tm_wday >= 1 && t.tm_wday <= 5 &&
                    ((settings.mornings && t.tm_hour >= kMorningStart && t.tm_hour < kMorningEnd) ||
                     (settings.evenings && t.tm_hour >= kEveningStart && t.tm_hour < kEveningEnd));
  return busy ? std::min(settings.busyMinutes, settings.transitMinutes) : settings.transitMinutes;
}

int lightPercent(bool night, const LightButton& button) { return button.on ? settings.buttonLight : night ? settings.nightLight : 0; }

int troubleLine(const Model& m, const Alert** alert) {
  if (!m.now || !m.alertsFetched || m.now - m.alertsFetched > 25 * 60) return -1;
  for (int i = 0; i < 2; i++) {
    if (!settings.lines[i].alerts) continue;
    for (const Alert& a : m.alerts) {
      if (!isBig(a) || !(a.lines & 1 << i)) continue;
      // Trouble elsewhere on the line takes over only once it stops the live trains here.
      // Judged on the fetched data, not the countdown, so the screen does not flip back and forth as trains pass.
      const bool live = !m.lines[i].scheduled && !m.lines[i].times.empty();
      if (a.effect != "DELAY" && !(a.stops & 1 << i) && live) continue;
      if (alert) *alert = &a;
      return i;
    }
  }
  return -1;
}

std::string alertTitle(const Alert& a, const LineConfig& l) {
  if (a.effect == "DELAY") {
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
