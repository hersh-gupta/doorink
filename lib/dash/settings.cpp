#include <ArduinoJson.h>

#include <algorithm>

#include "mbta.h"
#include "util.h"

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

// Exactly as it was given, or empty. Agencies put almost anything in their ids, so web addresses get them encoded.
std::string id(JsonVariantConst v) {
  const std::string s = v | "";
  return s == text(v, kMaxId) ? s : "";
}

size_t letters(const std::string& s) {
  return std::count_if(s.begin(), s.end(), [](char c) { return (static_cast<unsigned char>(c) & 0xC0) != 0x80; });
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
    : lines{{"OL", "train", "Oak Grove", "us-ma-MBTA_Orange", "us-ma-MBTA_place-bbsta", "Back Bay", 1, 5, true, "Orange Line", "SUBWAY", true},
            {"1", "bus", "Harvard", "us-ma-MBTA_1", "us-ma-MBTA_93", "Massachusetts Ave @ Newbury St", 0, 4, true, "1", "BUS"},
            {"GL", "train", "Medford", "us-ma-MBTA_Green-E", "us-ma-MBTA_place-prmnl", "Prudential", 1, 7, true, "Green Line E", "TRAM", true}} {}

const std::vector<Calendar>& Settings::shownCalendars() const {
  static const std::vector<Calendar> none;
  return calendarOn ? calendars : none;
}

std::string settingsJson(const Settings& s, bool links) {
  JsonDocument doc;
  const JsonArray stops = doc["stops"].to<JsonArray>();
  for (const LineConfig& l : s.lines) {
    const JsonObject o = stops.add<JsonObject>();
    o["badge"] = l.badge, o["kind"] = l.kind, o["dest"] = l.dest, o["route"] = l.route, o["stop"] = l.stop, o["name"] = l.name;
    o["direction"] = l.direction, o["walk"] = l.walkMinutes, o["alerts"] = l.alerts;
    o["line"] = l.line, o["mode"] = l.mode, o["whole"] = l.whole, o["live"] = l.live;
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
  const JsonObject p = doc["place"].to<JsonObject>();
  p["name"] = s.place.name, p["lat"] = s.place.latitude, p["lon"] = s.place.longitude, p["zone"] = s.place.zone;
  doc["fahrenheit"] = s.fahrenheit, doc["clock24"] = s.clock24;
  doc["calendarOn"] = s.calendarOn, doc["switchOff"] = s.switchOff;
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
    l.badge = text(o["badge"], 8), l.kind = text(o["kind"], 5), l.dest = text(o["dest"], 28), l.name = text(o["name"], 200);
    l.route = id(o["route"]), l.stop = id(o["stop"]);
    l.line = text(o["line"], kMaxId), l.mode = text(o["mode"], 24), l.whole = o["whole"] | false, l.live = o["live"] | true;
#if DOORINK_MBTA
    if (l.mode.empty()) fromOldSettings(l);
#endif
    for (const char ch : l.mode)
      if (!((ch >= 'A' && ch <= 'Z') || (ch >= '0' && ch <= '9') || ch == '_')) l.mode.clear();
    if (l.badge.empty() || letters(l.badge) > 4 || l.mode.empty() || l.route.empty() || l.stop.empty() || l.name.empty() || !number(o["direction"], 0, 1, l.direction) ||
        (l.kind != "train" && l.kind != "bus" && l.kind != "ferry"))
      return fail("One of the stops could not be read. Please pick it again.");
    if (l.dest.empty()) return fail("Every stop needs a short name of up to 14 letters.");
    if (!number(o["walk"], 0, 60, l.walkMinutes)) return fail("Walking times must be from 0 to 60 minutes.");
    l.alerts = o["alerts"] | true;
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
  s.calendarOn = doc["calendarOn"] | true;  // settings saved before these choices existed have them on
  s.switchOff = doc["switchOff"] | true;
  s.fahrenheit = doc["fahrenheit"] | true, s.clock24 = doc["clock24"] | false;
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
  // Settings saved before the place could be chosen keep the one it was then, Boston.
  if (const JsonObjectConst p = doc["place"]; !doc["place"].isNull()) {
    s.place.name = text(p["name"], 200), s.place.zone = p["zone"] | "America/New_York";
    if (s.place.name.empty() || !clockRule(s.place.zone) || !number(p["lat"], -9000, 9000, s.place.latitude) || !number(p["lon"], -18000, 18000, s.place.longitude))
      return fail("The place could not be read. Please pick it again.");
  }
  out = s;
  return true;
}

}  // namespace dash
