#include <ArduinoJson.h>

#include <algorithm>

#include "dash.h"

namespace dash {
namespace {

// Without control characters or outer spaces. Empty when it is missing, too long or not text.
std::string text(JsonVariantConst v, size_t most) {
  std::string s;
  for (const char ch : std::string(v | "")) s += static_cast<unsigned char>(ch) < 32 ? ' ' : ch;
  const size_t a = s.find_first_not_of(' ');
  if (a == std::string::npos) return "";
  s = s.substr(a, s.find_last_not_of(' ') - a + 1);
  return s.size() <= most ? s : "";
}

// These go into web addresses, so nothing but what the MBTA uses.
std::string id(JsonVariantConst v) {
  const std::string s = text(v, 40);
  for (const char ch : s)
    if (!((ch >= '0' && ch <= '9') || (ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') || ch == '-' || ch == '_')) return "";
  return s;
}

bool number(JsonVariantConst v, int low, int high, int& out) {
  if (!v.is<int>() || v.as<int>() < low || v.as<int>() > high) return false;
  out = v.as<int>();
  return true;
}

std::string site(const std::string& url) { return url.substr(8, url.find('/', 8) - 8); }

}  // namespace

Settings settings;

Settings::Settings()
    : lines{{"OL", "train", "Oak Grove", "Orange", "place-bbsta", "Back Bay", 1, 5},
            {"1", "bus", "Harvard", "1", "93", "Massachusetts Ave @ Newbury St", 0, 4},
            {"GL", "train", "Medford", "Green-E", "place-prmnl", "Prudential", 1, 7}} {}

std::string settingsJson(const Settings& s, bool links) {
  JsonDocument doc;
  const JsonArray stops = doc["stops"].to<JsonArray>();
  for (const LineConfig& l : s.lines) {
    const JsonObject o = stops.add<JsonObject>();
    o["badge"] = l.badge, o["kind"] = l.kind, o["dest"] = l.dest, o["route"] = l.route, o["stop"] = l.stop, o["name"] = l.name;
    o["direction"] = l.direction, o["walk"] = l.walkMinutes, o["alerts"] = l.alerts;
  }
  const JsonArray calendars = doc["calendars"].to<JsonArray>();
  for (size_t i = 0; i < s.calendars.size(); i++) {
    const JsonObject o = calendars.add<JsonObject>();
    o["label"] = s.calendars[i].label;
    if (links) o["url"] = s.calendars[i].url;
    else o["keep"] = i, o["site"] = site(s.calendars[i].url);
  }
  const JsonObject a = doc["alerts"].to<JsonObject>();
  a["trouble"] = s.alertTrouble, a["changes"] = s.alertChanges, a["planned"] = s.alertPlanned, a["access"] = s.alertAccess;
  const JsonObject u = doc["updates"].to<JsonObject>();
  u["transit"] = s.transitMinutes, u["busy"] = s.busyMinutes, u["weather"] = s.weatherMinutes, u["calendars"] = s.calendarMinutes;
  u["mornings"] = s.mornings, u["evenings"] = s.evenings;
  const JsonObject n = doc["night"].to<JsonObject>();
  n["start"] = s.nightStart, n["end"] = s.nightEnd, n["light"] = s.nightLight, n["button"] = s.buttonLight, n["warmth"] = s.nightWarmth;
  std::string json;
  serializeJson(doc, json);
  return json;
}

bool readSettings(const std::string& json, Settings& out, std::string& problem) {
  const auto fail = [&](const char* why) { return problem = why, false; };
  JsonDocument doc;
  if (deserializeJson(doc, json.data(), json.size()) || !doc["stops"].is<JsonArray>() || !doc["calendars"].is<JsonArray>())
    return fail("Those settings could not be read.");
  Settings s;
  s.lines.clear();
  for (JsonObjectConst o : doc["stops"].as<JsonArrayConst>()) {
    LineConfig l;
    l.badge = text(o["badge"], 4), l.kind = text(o["kind"], 5), l.dest = text(o["dest"], 28), l.name = text(o["name"], 80);
    l.route = id(o["route"]), l.stop = id(o["stop"]);
    if (l.badge.empty() || l.route.empty() || l.stop.empty() || l.name.empty() || !number(o["direction"], 0, 1, l.direction) ||
        (l.kind != "train" && l.kind != "bus" && l.kind != "ferry"))
      return fail("One of the stops could not be read. Please pick it again.");
    if (l.dest.empty()) return fail("Every stop needs a short name of up to 14 letters.");
    if (!number(o["walk"], 0, 60, l.walkMinutes)) return fail("Walking times must be from 0 to 60 minutes.");
    // Settings saved before this choice existed: on, except for the Green Line.
    l.alerts = o["alerts"] | (l.route.compare(0, 6, "Green-") != 0);
    s.lines.push_back(l);
  }
  if (s.lines.size() < static_cast<size_t>(kMinLines) || s.lines.size() > static_cast<size_t>(kMaxLines)) return fail("Keep two or three stops.");
  for (JsonObjectConst o : doc["calendars"].as<JsonArrayConst>()) {
    Calendar c;
    c.label = text(o["label"], 24);
    if (c.label.empty()) return fail("Every calendar needs a label of up to 12 letters.");
    int keep = -1;
    if (number(o["keep"], 0, kMaxCalendars, keep)) {
      if (keep >= static_cast<int>(out.calendars.size())) return fail("One of the calendars is gone. Please add it again.");
      c.url = out.calendars[keep].url;
    } else {
      c.url = calendarUrl(o["url"] | "");
    }
    if (c.url.empty()) return fail("A calendar link must start with https:// or webcal://.");
    s.calendars.push_back(c);
  }
  if (s.calendars.size() > static_cast<size_t>(kMaxCalendars)) return fail("There is room for four calendars.");
  const JsonObjectConst a = doc["alerts"], u = doc["updates"];
  s.alertTrouble = a["trouble"] | s.alertTrouble, s.alertChanges = a["changes"] | s.alertChanges;
  s.alertPlanned = a["planned"] | s.alertPlanned, s.alertAccess = a["access"] | s.alertAccess;
  s.mornings = u["mornings"] | s.mornings, s.evenings = u["evenings"] | s.evenings;
  if (!number(u["transit"], 2, 60, s.transitMinutes) || !number(u["busy"], 2, 60, s.busyMinutes) ||
      !number(u["weather"], 15, 240, s.weatherMinutes) || !number(u["calendars"], 30, 1440, s.calendarMinutes))
    return fail("One of the update times is out of range.");
  // Settings saved before the night ones existed are still good.
  if (const JsonObjectConst n = doc["night"]; !doc["night"].isNull()) {
    if (!number(n["start"], 0, 23, s.nightStart) || !number(n["end"], 0, 23, s.nightEnd) ||
        !number(n["light"], 0, 100, s.nightLight) || !number(n["button"], 1, 100, s.buttonLight) ||
        !number(n["warmth"], 0, 100, s.nightWarmth))
      return fail("One of the night settings is out of range.");
    if (s.nightStart == s.nightEnd) return fail("The night must start and end at different hours.");
  }
  out = s;
  return true;
}

}  // namespace dash
