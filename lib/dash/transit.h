#pragma once
// Departures, alerts and stop search from Transitous. Nothing here depends on the reader.
#include <ArduinoJson.h>

#include <functional>

#include "dash.h"

namespace dash {

// Splits an answer into the objects of its outermost list, as it downloads.
class ItemReader {
 public:
  explicit ItemReader(std::function<void(const std::string&)> found) : found_(std::move(found)) {}
  void feed(const char* data, size_t length);
  bool whole() const { return done_ && !broken_; }

 private:
  std::function<void(const std::string&)> found_;
  std::string open_, item_;
  size_t inside_ = 0;
  bool quoted_ = false, escaped_ = false, tooLong_ = false, done_ = false, broken_ = false;
};

struct Notes { std::vector<Alert> now, planned, access; };

// How to ask about a stop, learned from the answers and kept until it restarts.
struct Asking {
  static constexpr int kFew = 24, kMost = 192;
  int entries = kFew;   // how many departures, of all the lines there
  bool whole = false;   // the stop's own id was not enough
};
std::string departuresUrl(const LineConfig& l, const Asking& ask);

class DepartureReader {
 public:
  DepartureReader(const LineConfig& line, int index, time_t now);
  void feed(const char* data, size_t length) { items_.feed(data, length); }
  // False, changing nothing, unless a whole answer was read.
  bool finish(Departures& out, Notes& notes);
  // True when too few of the departures were this line's, after changing `ask` to do better.
  bool askAgain(Asking& ask) const;

 private:
  void item(const std::string& json);
  void alert(ArduinoJson::JsonObjectConst j);
  LineConfig line_;
  uint8_t bit_;
  time_t now_, horizon_;
  Departures d_;
  Notes notes_;
  int entries_ = 0, matches_ = 0;
  ItemReader items_;
};

// Replaces what `all` says about one line.
void mergeAlerts(std::vector<Alert>& all, int line, const std::vector<Alert>& found);

// For the phone page: stops by name, the nearest to `near` first, and the lines at one of them. json() is empty unless
// a whole answer was read.
std::string findStopsUrl(const std::string& words, const Place& near);
class StopFinder {
 public:
  StopFinder();
  void feed(const char* data, size_t length) { items_.feed(data, length); }
  std::string json() const;

 private:
  void item(const std::string& json);
  ArduinoJson::JsonDocument doc_;
  ItemReader items_;
};

std::string findLinesUrl(const std::string& stop);
class LineFinder {
 public:
  LineFinder(const std::string& asked, time_t now);
  void feed(const char* data, size_t length) { items_.feed(data, length); }
  std::string json() const;

 private:
  struct Found {
    std::string route, line, mode, stop, name;
    int direction = 0;
    bool whole = false, live = false;
    std::vector<std::string> to;
    std::vector<int> next;
  };
  void item(const std::string& json);
  std::string asked_;
  time_t now_;
  std::vector<Found> found_;
  ItemReader items_;
};

std::string kindOf(const std::string& mode);      // "train", "bus" or "ferry"
std::string badgeFor(const std::string& line);    // up to four letters: "OL" for "Orange Line"

}  // namespace dash
