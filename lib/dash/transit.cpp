// Departures, alerts and stop search from Transitous (https://transitous.org), which gathers the open data of transit
// agencies around the world. Answers are read one entry at a time as they arrive, so their size does not matter.
#include "transit.h"

#include <ArduinoJson.h>

#include <algorithm>
#include <cstring>

#include "util.h"

namespace dash {
namespace {

constexpr const char* kTransitous = "https://api.transitous.org/api/";
constexpr size_t kMaxItem = 96 * 1024;  // one entry; those with long alerts are the largest

std::string encode(const std::string& s) {
  static const char hex[] = "0123456789ABCDEF";
  std::string r;
  for (const unsigned char c : s) {
    if (isalnum(c) || strchr("-_.~", c)) r += static_cast<char>(c);
    else r += '%', r += hex[c >> 4], r += hex[c & 15];
  }
  return r;
}

std::string text(JsonVariantConst v) { return v | ""; }

// The name riders know the line by. Trains that go by their number in the feed are listed under their line.
std::string lineName(JsonObjectConst x) {
  for (const char* key : {"routeShortName", "routeLongName", "displayName"})
    if (const std::string s = text(x[key]); !s.empty()) return s;
  return "";
}

int directionOf(JsonObjectConst x) { return text(x["directionId"]) == "1"; }

std::string upper(std::string s) {
  for (char& c : s) c = c == ' ' ? '_' : static_cast<char>(toupper(static_cast<unsigned char>(c)));
  return s;
}

// "Delays of about 15 minutes" on the MBTA's scale, which alertTitle() turns back into words. 0: it does not say.
int delayOf(const std::string& header) {
  const size_t end = header.find(" min");
  if (end == std::string::npos || !end) return 0;
  size_t from = end;
  while (from && isdigit(static_cast<unsigned char>(header[from - 1]))) from--;
  if (from == end || end - from > 3) return 0;
  const int m = std::stoi(header.substr(from, end - from));
  return m <= 10 ? 3 : m <= 15 ? 4 : m <= 20 ? 5 : m <= 25 ? 6 : m <= 30 ? 7 : m < 60 ? 8 : 9;
}

// Ids begin with the name of the feed they come from: "us-ma-MBTA_Orange".
std::string feedOf(const std::string& id) { return id.substr(0, id.find('_')); }

// The agency's own word where it is one the screens know, or else the general one.
std::string effectOf(JsonObjectConst a) {
  const std::string detail = upper(text(a["effectDetail"])), effect = text(a["effect"]);
  for (const char* known : {"SUSPENSION", "NO_SERVICE", "SHUTTLE", "DELAY", "DETOUR", "SNOW_ROUTE", "SCHEDULE_CHANGE", "SERVICE_CHANGE",
                            "CANCELLATION", "ELEVATOR_CLOSURE", "ESCALATOR_CLOSURE", "STOP_CLOSURE", "STATION_CLOSURE", "DOCK_CLOSURE",
                            "STOP_MOVE", "STOP_MOVED"})
    if (detail == known) return detail;
  if (effect == "SIGNIFICANT_DELAYS") return text(a["severityLevel"]) == "SEVERE" ? "SEVERE_DELAY" : "DELAY";
  if (effect == "REDUCED_SERVICE" || effect == "MODIFIED_SERVICE") return "SERVICE_CHANGE";
  return effect;
}

}  // namespace

// ---- One entry at a time ----

void ItemReader::feed(const char* data, size_t length) {
  for (size_t i = 0; i < length && !broken_; i++) {
    const char c = data[i];
    if (inside_) {
      if (item_.size() < kMaxItem) item_ += c;
      else tooLong_ = true;
    }
    if (quoted_) {
      if (escaped_) escaped_ = false;
      else if (c == '\\') escaped_ = true;
      else if (c == '"') quoted_ = false;
      continue;
    }
    if (c == '"') {
      quoted_ = true;
    } else if (c == '{' || c == '[') {
      if (done_) broken_ = true;
      if (c == '{' && !inside_ && !open_.empty() && open_.back() == '[') {
        inside_ = open_.size() + 1;
        item_ = "{", tooLong_ = false;
      }
      open_ += c;
      if (open_.size() > 40) broken_ = true;
    } else if (c == '}' || c == ']') {
      if (open_.empty() || open_.back() != (c == '}' ? '{' : '[')) {
        broken_ = true;
        break;
      }
      if (inside_ && open_.size() == inside_) {
        inside_ = 0;
        if (!tooLong_) found_(item_);
        item_.clear();
      }
      open_.pop_back();
      if (open_.empty()) done_ = true;
    } else if (open_.empty() && !strchr(" \r\n\t", c)) {
      broken_ = true;  // not JSON at all, such as an error page
    }
  }
}

// ---- Departures ----

std::string departuresUrl(const LineConfig& l, const Asking& ask) {
  const bool whole = l.whole || ask.whole;
  std::string u = std::string(kTransitous) + "v5/stoptimes?stopId=" + encode(l.stop) + "&n=" + std::to_string(whole ? ask.entries : 12);
  // A stop of its own can be asked for alone. At a station every platform is included, so only the kind of transport
  // narrows it down.
  if (!whole) return u + "&window=5400&radius=0&exactRadius=true";
  return l.mode.empty() ? u : u + "&mode=" + encode(l.mode);
}

DepartureReader::DepartureReader(const LineConfig& line, int index, time_t now)
    : line_(line), bit_(1 << index), now_(now), horizon_(midnight(now, 7)), items_([this](const std::string& s) { item(s); }) {}

void DepartureReader::item(const std::string& json) {
  static const JsonDocument filter = [] {
    JsonDocument f;
    for (const char* k : {"mode", "routeId", "routeShortName", "routeLongName", "displayName", "directionId", "tripId", "realTime", "cancelled",
                          "tripCancelled", "pickupDropoffType"})
      f[k] = true;
    f["place"]["departure"] = true, f["place"]["pickupType"] = true, f["place"]["name"] = true;
    const JsonObject a = f["place"]["alerts"][0].to<JsonObject>();
    for (const char* k : {"effect", "effectDetail", "severityLevel", "headerText", "impactPeriod"}) a[k] = true;
    return f;
  }();
  JsonDocument doc;
  if (deserializeJson(doc, json.data(), json.size(), DeserializationOption::Filter(filter))) return;
  const JsonObjectConst x = doc.as<JsonObjectConst>();
  entries_++;
  // Some agencies give their lines new ids with every timetable, so the name will do as well.
  const std::string route = text(x["routeId"]);
  if (route != line_.route && (line_.line.empty() || lineName(x) != line_.line || text(x["mode"]) != line_.mode || feedOf(route) != feedOf(line_.route)))
    return;
  if (directionOf(x) != line_.direction) return;
  const JsonObjectConst place = x["place"];
  const time_t t = parseTime(place["departure"] | "");
  if (!t || text(place["pickupType"]) == "NOT_ALLOWED" || text(x["pickupDropoffType"]) == "NOT_ALLOWED") return;
  matches_++;
  const std::string trip = text(x["tripId"]);
  // A stop's neighbors are listed too, so one bus can be there twice. The stop that was picked counts.
  for (auto* list : {&d_.times, &d_.timetable}) {
    const auto same = std::find_if(list->begin(), list->end(), [&](const Departure& d) { return !trip.empty() && d.trip == trip; });
    if (same == list->end()) continue;
    if (text(place["name"]) != line_.name) return;
    list->erase(same);
    break;
  }
  if ((x["cancelled"] | false) || (x["tripCancelled"] | false)) d_.canceled.push_back(trip);
  else ((x["realTime"] | false) ? d_.times : d_.timetable).emplace_back(t, trip);
  for (JsonObjectConst a : place["alerts"].as<JsonArrayConst>()) alert(a);
}

void DepartureReader::alert(JsonObjectConst j) {
  Alert a;
  a.header = text(j["headerText"]);
  const auto same = [&](const Alert& b) { return b.header == a.header; };
  for (const auto* list : {&notes_.now, &notes_.planned, &notes_.access})
    if (std::any_of(list->begin(), list->end(), same)) return;  // it comes with every departure
  a.effect = effectOf(j);
  if (a.effect == "DELAY") a.severity = delayOf(a.header);
  a.lines = bit_;
  const bool access = text(j["effect"]) == "ACCESSIBILITY_ISSUE";
  // Whether it is this very stop that is cut off is not said, so the live times decide that.
  if (access || a.effect.compare(0, 4, "STOP") == 0 || a.effect.compare(0, 4, "STAT") == 0 || a.effect.compare(0, 4, "DOCK") == 0) a.stops = bit_;
  bool active = false;
  time_t next = 0;
  const JsonArrayConst periods = j["impactPeriod"];
  for (JsonObjectConst p : periods) {
    const time_t start = parseTime(p["start"] | ""), end = parseTime(p["end"] | "");
    if (start <= now_ && (!end || now_ < end)) active = true, a.start = start;
    if (start > now_ && start < horizon_ && (!next || start < next)) next = start;
  }
  if (!periods.size()) active = true;
  if (active && !a.start) a.start = now_;
  if (!active) a.start = next;
  if (active) (access ? notes_.access : notes_.now).push_back(a);
  else if (next && !access) notes_.planned.push_back(a);
}

bool DepartureReader::finish(Departures& out, Notes& notes) {
  if (!items_.whole()) return false;
  sortByTime(d_.times), sortByTime(d_.timetable);
  // Two agencies may both list one train, each with an id of its own.
  const auto sameTime = [](const Departure& a, const Departure& b) { return a.at == b.at; };
  d_.times.erase(std::unique(d_.times.begin(), d_.times.end(), sameTime), d_.times.end());
  d_.timetable.erase(std::unique(d_.timetable.begin(), d_.timetable.end(), sameTime), d_.timetable.end());
  out = d_;
  notes = notes_;
  return true;
}

bool DepartureReader::askAgain(Asking& ask) const {
  const bool whole = line_.whole || ask.whole;
  if (!whole) {
    // Nothing under the stop's own id: it belongs to a station, or the line now leaves from the platform next to it.
    if (matches_) return false;
    return ask.whole = true;
  }
  if (matches_ > 9 && ask.entries > Asking::kFew) ask.entries /= 2;  // next time
  if (matches_ >= 4 || entries_ < ask.entries || ask.entries >= Asking::kMost) return false;
  ask.entries = std::min(ask.entries * 2, Asking::kMost);
  return true;
}

void mergeAlerts(std::vector<Alert>& all, int line, const std::vector<Alert>& found) {
  const uint8_t bit = 1 << line;
  for (Alert& a : all) a.lines &= ~bit, a.stops &= ~bit;
  for (const Alert& f : found) {
    const auto same = std::find_if(all.begin(), all.end(), [&](const Alert& a) { return a.header == f.header && a.effect == f.effect; });
    if (same != all.end()) same->lines |= f.lines, same->stops |= f.stops;
    else all.push_back(f);
  }
  all.erase(std::remove_if(all.begin(), all.end(), [](const Alert& a) { return !a.lines; }), all.end());
}

// ---- Finding a stop, for the phone page ----

std::string findStopsUrl(const std::string& words, const Place& near) {
  return std::string(kTransitous) + "v1/geocode?type=STOP&placeBias=5&place=" + coordinate(near.latitude) + "," + coordinate(near.longitude) +
         "&text=" + encode(words);
}

std::string findLinesUrl(const std::string& stop) {
  return std::string(kTransitous) + "v5/stoptimes?n=120&withAlerts=false&stopId=" + encode(stop);
}

StopFinder::StopFinder() : items_([this](const std::string& s) { item(s); }) { doc_["stops"].to<JsonArray>(); }

void StopFinder::item(const std::string& json) {
  JsonDocument doc;
  const JsonArray stops = doc_["stops"];
  if (stops.size() >= 10 || deserializeJson(doc, json.data(), json.size())) return;
  if (text(doc["type"]) != "STOP" || text(doc["id"]).empty() || text(doc["id"]).size() > kMaxId) return;
  const JsonObject o = stops.add<JsonObject>();
  o["id"] = doc["id"], o["name"] = doc["name"];
  std::string area;
  for (JsonObjectConst a : doc["areas"].as<JsonArrayConst>())
    if (a["default"] | false) area = text(a["name"]);
  const std::string country = text(doc["country"]);
  o["area"] = area.empty() ? country : country.empty() ? area : area + ", " + country;
}

std::string StopFinder::json() const {
  std::string s;
  if (items_.whole()) serializeJson(doc_, s);
  return s;
}

LineFinder::LineFinder(const std::string& asked, time_t now) : asked_(asked), now_(now), items_([this](const std::string& s) { item(s); }) {}

void LineFinder::item(const std::string& json) {
  JsonDocument doc;
  if (deserializeJson(doc, json.data(), json.size())) return;
  const JsonObjectConst x = doc.as<JsonObjectConst>(), place = x["place"];
  const time_t t = parseTime(place["departure"] | "");
  if (!t || (x["cancelled"] | false) || (x["tripCancelled"] | false) || text(place["pickupType"]) == "NOT_ALLOWED" ||
      text(x["pickupDropoffType"]) == "NOT_ALLOWED")
    return;
  Found f;
  f.route = text(x["routeId"]), f.direction = directionOf(x);
  f.name = text(place["name"]);
  // Stops nearby are listed as well. Each is a choice of its own, but platforms with one name belong together.
  auto it = std::find_if(found_.begin(), found_.end(), [&](const Found& g) { return g.route == f.route && g.direction == f.direction && g.name == f.name; });
  const std::string own = text(place["stopId"]), parent = text(place["parentId"]);
  if (it == found_.end()) {
    if (found_.size() >= 60 || f.route.empty() || f.route.size() > kMaxId) return;
    f.line = lineName(x), f.mode = text(x["mode"]);
    f.stop = parent.empty() ? own : parent, f.whole = !parent.empty();
    found_.push_back(f);
    it = found_.end() - 1;
  } else if (it->stop != (parent.empty() ? own : parent)) {
    it->stop = asked_, it->whole = true;  // it leaves from more than one place here
  }
  const std::string to = text(x["headsign"]);
  if (!to.empty() && it->to.size() < 3 && std::find(it->to.begin(), it->to.end(), to) == it->to.end()) it->to.push_back(to);
  if (it->next.size() < 3) it->next.push_back(std::max<int>(0, static_cast<int>((t - now_) / 60)));
  if (x["realTime"] | false) it->live = true;
}

std::string LineFinder::json() const {
  if (!items_.whole()) return "";
  JsonDocument doc;
  const JsonArray lines = doc["lines"].to<JsonArray>();
  for (const Found& f : found_) {
    if (f.stop.empty() || f.stop.size() > kMaxId) continue;
    const JsonObject o = lines.add<JsonObject>();
    o["route"] = f.route, o["line"] = f.line.size() > kMaxId ? "" : f.line, o["mode"] = f.mode, o["kind"] = kindOf(f.mode), o["badge"] = badgeFor(f.line);
    o["direction"] = f.direction, o["stop"] = f.stop, o["whole"] = f.whole, o["name"] = f.name, o["live"] = f.live;
    for (const std::string& t : f.to) o["to"].add(t);
    for (const int n : f.next) o["next"].add(n);
  }
  std::string s;
  serializeJson(doc, s);
  return s;
}

std::string kindOf(const std::string& mode) {
  return mode == "BUS" || mode == "COACH" ? "bus" : mode == "FERRY" ? "ferry" : "train";
}

std::string badgeFor(const std::string& line) {
  std::string s = line;
  bool named = false;
  if (s.size() > 5 && s.compare(s.size() - 5, 5, " Line") == 0) s.resize(s.size() - 5), named = true;
  std::string letters, initials;
  bool begins = true;
  for (const char c : s) {
    const bool plain = isalnum(static_cast<unsigned char>(c));
    if (plain) letters += static_cast<char>(toupper(static_cast<unsigned char>(c)));
    if (plain && begins) initials += static_cast<char>(toupper(static_cast<unsigned char>(c)));
    begins = !plain;
  }
  if (letters.empty()) return "?";
  if (letters.size() <= 3 || (!named && letters.size() == 4)) return letters;  // "C Line" is C, and "SL1" is SL1
  if (named) return initials.substr(0, 3) + "L";                               // "Orange Line" is OL
  return initials.size() > 1 ? initials.substr(0, 4) : letters.substr(0, 3);
}

}  // namespace dash
