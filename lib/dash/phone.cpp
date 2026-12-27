#include "phone.h"

#include <ArduinoJson.h>

#include "transit.h"

namespace dash {

PhonePage::Reply PhonePage::handle(const std::string& path, const std::string& code, const std::string& body) {
  const auto problem = [](int status, const std::string& words) {
    JsonDocument d;
    d["error"] = words;
    std::string s;
    serializeJson(d, s);
    return Reply{status, s};
  };
  if (locked()) return problem(403, "Too many wrong codes. Open the page again from the reader.");
  if (code != code_) {
    if (!code.empty()) wrong_++;
    return problem(403, "That is not the code on the reader.");
  }
  if (path == "/api/ping") return {200, "{}"};
  if (path == "/api/settings") {
    const auto yes = [](bool b) { return b ? "true" : "false"; };
    return {200, std::string("{\"reader\":{\"light\":") + yes(!!reader_.tryLight) + ",\"switch\":" + yes(reader_.hasSwitch) + "}," +
                     settingsJson(settings_, false).substr(1)};
  }
  // The reader looks stops up, not the phone: Transitous wants to be told which program is asking. Only ids and words
  // come from the phone, never an address.
  if (path == "/api/stops" || path == "/api/lines") {
    JsonDocument d;
    deserializeJson(d, body.data(), body.size());
    const std::string words = d["text"] | "", stop = d["stop"] | "";
    std::string found;
    if (path == "/api/stops") {
      Place near;
      near.latitude = d["lat"] | near.latitude, near.longitude = d["lon"] | near.longitude;
      if (words.empty() || words.size() > 100 || abs(near.latitude) > 9000 || abs(near.longitude) > 18000) return problem(400, "Type a stop's name.");
      StopFinder finder;
      if (reader_.ask(findStopsUrl(words, near), [&](const char* data, size_t n) { finder.feed(data, n); })) found = finder.json();
    } else {
      if (stop.empty() || stop.size() > kMaxId) return problem(400, "Pick a stop first.");
      LineFinder finder(stop, time(nullptr));
      if (reader_.ask(findLinesUrl(stop), [&](const char* data, size_t n) { finder.feed(data, n); })) found = finder.json();
    }
    return found.empty() ? problem(400, "Transitous, where the stops come from, did not answer. Try again in a minute.") : Reply{200, found};
  }
  if (path == "/api/calendar") {
    JsonDocument d;
    if (deserializeJson(d, body.data(), body.size())) return problem(400, "That could not be read.");
    const std::string url = calendarUrl(d["url"] | "");
    if (url.empty()) return problem(400, "The link must start with https:// or webcal://.");
    const int events = reader_.tryCalendar(url);
    if (events < 0) return problem(400, "The reader could not read a calendar at that link.");
    return {200, "{\"events\":" + std::to_string(events) + "}"};
  }
  if (path == "/api/light") {
    JsonDocument d;
    deserializeJson(d, body.data(), body.size());
    const int light = d["light"] | -1, warmth = d["warmth"] | -1;
    if (light < 0 || light > 100 || warmth < 0 || warmth > 100) return problem(400, "That light is out of range.");
    if (reader_.tryLight) reader_.tryLight(light, warmth);
    return {200, "{}"};
  }
  if (path == "/api/save") {
    std::string why;
    if (!readSettings(body, settings_, why)) return problem(400, why);
    saved_ = true;
    return {200, "{}"};
  }
  return problem(404, "Not found.");
}

}  // namespace dash
