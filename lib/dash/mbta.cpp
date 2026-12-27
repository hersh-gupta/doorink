// The MBTA's own service: a way around Transitous when it is down. Only in builds made with -DDOORINK_MBTA=1, and only
// for stops of the MBTA.
#include "mbta.h"

#if DOORINK_MBTA
#include <ArduinoJson.h>

#include <algorithm>
#include <cstring>

#include "util.h"

namespace dash {
namespace {

constexpr const char* kPrefix = "us-ma-MBTA_";  // Transitous puts this before the MBTA's own ids
std::string own(const std::string& id) { return id.compare(0, strlen(kPrefix), kPrefix) ? id : id.substr(strlen(kPrefix)); }

constexpr const char* kMbta = "https://api-v3.mbta.com";

bool parse(const std::string& json, JsonDocument& doc) {
  return !deserializeJson(doc, json.data(), json.size()) && doc["data"].is<JsonArray>();
}

std::string routes() {
  std::string r;
  for (const LineConfig& l : settings.lines)
    if (fromMbta(l)) r += (r.empty() ? "" : ",") + own(l.route);
  return r;
}

constexpr const char* kAlertFields = "&fields%5Balert%5D=header,effect,severity,active_period,informed_entity";

}  // namespace

bool fromMbta(const LineConfig& l) { return !l.route.compare(0, strlen(kPrefix), kPrefix); }

void fromOldSettings(LineConfig& l) {
  if (l.route.empty() || l.stop.empty()) return;
  const auto begins = [&](const std::string& s, const char* with) { return !s.compare(0, strlen(with), with); };
  l.mode = l.kind == "bus" ? "BUS" : l.kind == "ferry" ? "FERRY" : begins(l.route, "CR-") ? "REGIONAL_RAIL"
           : begins(l.route, "Green-") || l.route == "Mattapan" ? "TRAM" : "SUBWAY";
  l.whole = begins(l.stop, "place-");
  l.route = kPrefix + l.route, l.stop = kPrefix + l.stop;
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
    if (const time_t t = parseTime(a["departure_time"] | "")) d.times.emplace_back(t, p["relationships"]["trip"]["data"]["id"] | "");
  }
  sortByTime(d.times);
  out = d;
  return true;
}

bool parseSchedules(const std::string& json, Departures& out) {
  JsonDocument doc;
  if (!parse(json, doc)) return false;
  out.timetable.clear();
  for (JsonObject p : doc["data"].as<JsonArray>())
    if (const time_t t = parseTime(p["attributes"]["departure_time"] | "")) out.timetable.emplace_back(t, p["relationships"]["trip"]["data"]["id"] | "");
  sortByTime(out.timetable);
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
        if (!fromMbta(l) || own(l.route) != route) continue;
        if (!e["direction_id"].isNull() && e["direction_id"].as<int>() != l.direction) continue;
        if (!e["trip"].isNull()) continue;  // about one trip, not the line
        a.lines |= 1 << i;
        if (!*stop || own(l.stop) == stop) a.stops |= 1 << i;
      }
    }
    if (a.lines) found.push_back(a);
  }
  out = found;
  return true;
}

std::string predictionsUrl(const LineConfig& l) {
  return std::string(kMbta) + "/predictions?filter%5Bstop%5D=" + own(l.stop) + "&filter%5Broute%5D=" + own(l.route) +
         "&filter%5Bdirection_id%5D=" + std::to_string(l.direction) +
         "&sort=departure_time&page%5Blimit%5D=20&fields%5Bprediction%5D=departure_time,schedule_relationship";
}

std::string schedulesUrl(const LineConfig& l, time_t now) {
  // The MBTA's day runs to about 3 AM: 1:30 AM is 25:30 of the day before.
  const time_t shifted = now - 3 * 3600;
  const struct tm day = localTime(shifted), t = localTime(now);
  char when[48];
  snprintf(when, sizeof when, "&filter%%5Bdate%%5D=%04d-%02d-%02d", day.tm_year + 1900, day.tm_mon + 1, day.tm_mday);
  char from[40];
  snprintf(from, sizeof from, "&filter%%5Bmin_time%%5D=%02d:%02d", t.tm_hour < 3 ? t.tm_hour + 24 : t.tm_hour, t.tm_min);
  return std::string(kMbta) + "/schedules?filter%5Bstop%5D=" + own(l.stop) + "&filter%5Broute%5D=" + own(l.route) +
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
  for (const LineConfig& l : settings.lines)
    if (fromMbta(l)) stops += (stops.empty() ? "" : ",") + own(l.stop);
  return std::string(kMbta) + "/alerts?filter%5Bstop%5D=" + stops +
         "&filter%5Bactivity%5D=USING_WHEELCHAIR,USING_ESCALATOR&filter%5Bdatetime%5D=NOW" + kAlertFields;
}

void carryOver(Departures& d, const Departures& before, time_t now) {
  d.timetable = before.timetable, d.timetableFetched = before.timetableFetched;
  // A trip that was due by now has passed. One that was due later has only lost its live time.
  for (const Departure& t : before.times)
    if (t.at <= now + 3 * 60 && !has(d.times, t.trip)) d.gone.push_back(t.trip);
  for (const std::string& trip : before.gone)
    if (d.gone.size() < 40 && !has(d.times, trip)) d.gone.push_back(trip);
}

}  // namespace dash
#endif
