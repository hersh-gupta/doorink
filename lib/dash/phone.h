#pragma once
// What the phone page can ask of the reader. The Wi-Fi and web server are elsewhere, so this runs on a PC too.
#include <atomic>
#include <functional>
#include <string>

#include "dash.h"

namespace dash {

class PhonePage {
 public:
  // What the reader this runs on can do.
  struct Reader {
    // Reads a calendar link and returns how many events it has in the days kept, or -1 when it is not a calendar.
    std::function<int(const std::string& url)> tryCalendar;
    // Shows this light now, so the choice can be seen before it is saved. Empty when it has no light.
    std::function<void(int percent, int warmth)> tryLight;
    // Downloads from Transitous, handing over the answer in pieces. False when it did not get all of it.
    std::function<bool(const std::string& url, const std::function<void(const char*, size_t)>& piece)> ask;
    bool hasSwitch = true;
  };
  struct Reply { int status; std::string json; };

  PhonePage(const Settings& now, const std::string& code, Reader reader)
      : settings_(now), code_(code), reader_(std::move(reader)) {}

  Reply handle(const std::string& path, const std::string& code, const std::string& body);
  bool saved() const { return saved_; }          // settings() holds the new ones: time to close
  bool locked() const { return wrong_ >= 5; }    // too many wrong codes: time to close
  const Settings& settings() const { return settings_; }

 private:
  Settings settings_;
  std::string code_;
  Reader reader_;
  // Read by the main program while the web server's own task answers.
  std::atomic<int> wrong_{0};
  std::atomic<bool> saved_{false};
};

}  // namespace dash
