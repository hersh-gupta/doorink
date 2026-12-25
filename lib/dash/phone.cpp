#include "phone.h"

#include <ArduinoJson.h>

namespace dash {

PhonePage::Reply PhonePage::handle(const std::string& path, const std::string& code, const std::string& body) {
  const auto problem = [](int status, const std::string& words) {
    JsonDocument d;
    d["error"] = words;
    std::string s;
    serializeJson(d, s);
    return Reply{status, s};
  };
  if (locked()) return problem(403, "Too many wrong codes. Open the page again from the Picco.");
  if (code != code_) {
    if (!code.empty()) wrong_++;
    return problem(403, "That is not the code on the Picco.");
  }
  if (path == "/api/ping") return {200, "{}"};
  if (path == "/api/settings") return {200, settingsJson(settings_, false)};
  if (path == "/api/calendar") {
    JsonDocument d;
    if (deserializeJson(d, body.data(), body.size())) return problem(400, "That could not be read.");
    const std::string url = calendarUrl(d["url"] | "");
    if (url.empty()) return problem(400, "The link must start with https:// or webcal://.");
    const int events = try_(url);
    if (events < 0) return problem(400, "The Picco could not read a calendar at that link.");
    return {200, "{\"events\":" + std::to_string(events) + "}"};
  }
  if (path == "/api/light") {
    JsonDocument d;
    deserializeJson(d, body.data(), body.size());
    const int light = d["light"] | -1, warmth = d["warmth"] | -1;
    if (light < 0 || light > 100 || warmth < 0 || warmth > 100) return problem(400, "That light is out of range.");
    light_(light, warmth);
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
