#pragma once
// What the phone page can ask of the Picco. The Wi-Fi and web server are elsewhere, so this runs on a PC too.
#include <atomic>
#include <functional>
#include <string>

#include "dash.h"

namespace dash {

class PhonePage {
 public:
  // Reads a calendar link and returns how many events it has in the days kept, or -1 when it is not a calendar.
  using TryCalendar = std::function<int(const std::string& url)>;
  // Shows this light on the Picco now, so the choice can be seen before it is saved.
  using TryLight = std::function<void(int percent, int warmth)>;
  struct Reply { int status; std::string json; };

  PhonePage(const Settings& now, const std::string& code, TryCalendar tryCalendar, TryLight tryLight)
      : settings_(now), code_(code), try_(std::move(tryCalendar)), light_(std::move(tryLight)) {}

  Reply handle(const std::string& path, const std::string& code, const std::string& body);
  bool saved() const { return saved_; }          // settings() holds the new ones: time to close
  bool locked() const { return wrong_ >= 5; }    // too many wrong codes: time to close
  const Settings& settings() const { return settings_; }

 private:
  Settings settings_;
  std::string code_;
  TryCalendar try_;
  TryLight light_;
  // Read by the main program while the web server's own task answers.
  std::atomic<int> wrong_{0};
  std::atomic<bool> saved_{false};
};

}  // namespace dash
