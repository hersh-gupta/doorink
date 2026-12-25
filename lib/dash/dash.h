#pragma once
// The dashboard's data: reading the feeds, and deciding what to show. No Picco code in here.
#include <ctime>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "CalEvents.h"
#include "config.h"
#include "gfx.h"

namespace dash {

struct LineConfig {
  std::string badge, kind;  // kind: "train", "bus" or "ferry"
  std::string dest;         // as shown: "Oak Grove"
  std::string route, stop;  // MBTA ids
  std::string name;         // the stop's name, for the phone page
  int direction = 0;
  int walkMinutes = 5;      // departures sooner than this are not shown
  bool alerts = true;       // off: no words and no trouble screen for this stop
};

struct Calendar {
  std::string label;  // "Home"
  std::string url;    // private: anyone who has it can read the calendar. Never print it.
};

// Everything the phone page can change.
struct Settings {
  Settings();  // the stops and times it starts out with, and no calendars
  // The first two are on the main screen. The third stands in when one of them is in trouble.
  std::vector<LineConfig> lines;
  std::vector<Calendar> calendars;
  // Which alerts get the words beside the clock, for the stops that want any. The trouble screen does not depend on these.
  bool alertTrouble = true, alertChanges = true, alertPlanned = true, alertAccess = false;
  // How often to fetch, in minutes. The countdowns still move every minute in between.
  int transitMinutes = 10, busyMinutes = 3, weatherMinutes = 30, calendarMinutes = 120;
  int nightStart = 22, nightEnd = 6;     // hours: black screen, low light
  int nightLight = 5, buttonLight = 30;  // percent; at night (0 is none), and after pressing Down
  int nightWarmth = 100;                 // percent, from white to amber, for both
  bool mornings = true, evenings = false;  // use busyMinutes on weekdays, 7 to 10 AM and 4 to 7 PM
};
extern Settings settings;

// With `links`, everything, to be stored. Without, for the phone: calendars by name and site only.
std::string settingsJson(const Settings& s, bool links);
// Checks everything before changing anything. A calendar may give "keep", its number in `out`, instead of a link.
// On false, `problem` says what is wrong in words for the person at the phone.
bool readSettings(const std::string& json, Settings& out, std::string& problem);

struct Departures {
  std::vector<time_t> times;          // in order
  std::vector<std::string> canceled;  // trips the MBTA says will not stop here
  bool scheduled = false;             // from the timetable, because no live times were available
  time_t fetched = 0;                 // 0: never
};

struct Alert {
  std::string effect, header;
  int severity = 0;
  time_t start = 0;
  uint8_t lines = 0;  // bit per settings.lines entry that it touches in our direction
  uint8_t stops = 0;  // bit per settings.lines entry whose own stop it covers
};

struct Day { time_t date = 0; int code = 0, high = 0, low = 0; };
struct Weather {
  int temp = 0, feels = 0, code = 0;
  bool isDay = true;
  std::vector<Day> days;  // today first
  time_t fetched = 0;
};

struct Model {
  time_t now = 0;  // 0: the clock is not set
  Departures lines[kMaxLines];
  std::vector<Alert> alerts;
  time_t alertsFetched = 0;
  std::vector<Alert> planned, access;  // work in the coming week; elevators and escalators at our stops
  time_t noticesFetched = 0;
  Weather weather;
  std::vector<Calendar> calendars;
  std::vector<cal::Occurrence> events;  // by start, on the wall clock; `calendar` is an index into `calendars`
  time_t calendarsFetched = 0;
  int battery = -1;  // percent
  bool plugged = false;
  bool hasWifi = true;  // a network has been set up
};

// Each returns false, leaving the result alone, when the text is not a valid answer.
bool parsePredictions(const std::string& json, Departures& out);
// Timetable times, leaving out the trips in out.canceled.
bool parseSchedules(const std::string& json, Departures& out);
// The alerts in force now. With daysAhead, only those that are not yet, but will be before that many midnights.
bool parseAlerts(const std::string& json, time_t now, std::vector<Alert>& out, int daysAhead = 0);
bool parseWeather(const std::string& json, Weather& out);
time_t parseTime(const char* iso);  // "2026-12-25T14:44:12-05:00"; 0 when it is not one

// Reads one calendar as it downloads, keeping only the days that can be shown.
class CalendarReader {
 public:
  CalendarReader(time_t now, uint8_t index);
  ~CalendarReader();
  void feed(const char* data, size_t length);
  // Replaces that calendar's events. False, changing nothing, unless a whole calendar was read.
  bool finish(std::vector<cal::Occurrence>& events);
  std::string report() const;  // counts and problems, without anything private

 private:
  struct State;
  std::unique_ptr<State> state_;
};
// Accepts https:// and webcal:// links, and returns the https:// one. Empty when it is neither.
std::string calendarUrl(const std::string& typed);
int64_t wallTime(time_t t);  // seconds since 1970 on the clock's face, as events use
// The event worth showing: the next one starting today, or an all-day one, or the first one tomorrow. May be null.
const cal::Occurrence* nextEvent(const Model& m);
const cal::Occurrence* firstEventOn(const Model& m, int daysAhead);
std::string eventTime(const cal::Occurrence& e);  // "3:30" or "All day"

std::string predictionsUrl(const LineConfig& l);
std::string schedulesUrl(const LineConfig& l, time_t now);
std::string alertsUrl();
std::string plannedUrl();
std::string accessUrl();
std::string weatherUrl();

// Minutes to the departures that can still be reached on foot. Empty when the data is too old to trust.
std::vector<int> minutesToGo(const Model& m, int line);
bool isNight(time_t now);

// The light that the Down button turns on, and that never stays on by itself. Times are millis(), which wraps around.
struct LightButton {
  static constexpr uint32_t kMs = 60000;
  bool on = false;
  uint32_t since = 0;
  void press(uint32_t now) { on = !on, since = now; }
  void expire(uint32_t now) { if (now - since >= kMs) on = false; }
  // How long a nap may last before the light has to go off.
  uint32_t nap(uint32_t now, uint32_t most) const {
    if (!on) return most;
    const uint32_t gone = now - since, left = gone < kMs ? kMs - gone : 1;
    return left < most ? left : most;
  }
};
// How bright the light should be now, in percent.
int lightPercent(bool night, const LightButton& button);
int transitInterval(time_t now);  // minutes
// The line whose trouble takes over the screen, or -1.
int troubleLine(const Model& m, const Alert** alert = nullptr);
std::string alertTitle(const Alert& a, const LineConfig& l);
std::string alertDetail(const Alert& a);
Icon weatherIcon(int code, bool isDay);

enum class Screen { Main, Trouble, Night };
Screen screenFor(const Model& m);
void drawMain(Canvas& c, const Model& m);
void drawTrouble(Canvas& c, const Model& m);
void drawCalendar(Canvas& c, const Model& m);
void drawNight(Canvas& c, const Model& m);  // drawn black on white; the caller inverts it


struct Status {
  int battery = -1;
  bool plugged = false;
  int startPercent = -1;       // when it was unplugged
  long unpluggedMinutes = 0;
  std::string wifi, updated;
};
void drawStatus(Canvas& c, const Status& s);
// How to join the Picco's own setup network: a QR code, and the same in words.
void drawSetup(Canvas& c, const std::string& network, const std::string& password, const std::string& message);
// Where to find the phone page: a QR code that opens it, and the same in words.
void drawPhone(Canvas& c, const std::string& address, const std::string& code);
void drawMessage(Canvas& c, const std::string& title, const std::string& detail);
std::string clockText(time_t t);

}  // namespace dash
