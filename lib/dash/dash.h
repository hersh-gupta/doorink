#pragma once
// The dashboard's data: reading the feeds, and deciding what to show. Nothing in here depends on the reader.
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
  std::string route, stop;  // Transitous ids
  std::string name;         // the stop's name, for the phone page
  int direction = 0;
  int walkMinutes = 5;      // departures sooner than this are not shown
  bool alerts = true;       // off: no words and no trouble screen for this stop
  std::string line, mode;   // the line's own name, "Orange Line", and its kind to Transitous, "SUBWAY"
  bool whole = false;       // `stop` is a station with platforms of its own, or several stops with one name
  bool live = true;         // it had live times when it was picked
};

struct Calendar {
  std::string label;  // "Home"
  std::string url;    // private: anyone who has it can read the calendar. Never print it.
};

// Where the reader is: for the weather, the clock, and which stops to look among first. In hundredths of a degree, about a kilometer: no closer to anyone's home than that.
struct Place {
  std::string name = "Boston, Massachusetts";  // only for the phone page
  int latitude = 4236, longitude = -7106;
  std::string zone = "America/New_York";  // also the clock's
  bool operator==(const Place&) const = default;
};

// Everything the phone page can change.
struct Settings {
  Settings();  // the stops and times it starts out with, and no calendars
  // The first two are on the main screen. The third stands in when one of them is in trouble.
  std::vector<LineConfig> lines;
  Place place;
  bool fahrenheit = true, clock24 = false;
  std::vector<Calendar> calendars;
  bool calendarOn = true;  // off: nothing is downloaded or shown, but the links stay saved
  const std::vector<Calendar>& shownCalendars() const;
  // Which alerts get the words beside the clock, for the stops that want any. The trouble screen does not depend on these.
  bool alertTrouble = true, alertChanges = true, alertPlanned = true, alertAccess = false;
  // How often to fetch, in minutes. The countdowns still move every minute in between.
  int transitMinutes = 10, busyMinutes = 3, weatherMinutes = 30, calendarMinutes = 120;
  int nightStart = 22, nightEnd = 6;     // hours: black screen, low light
  int nightLight = 5, buttonLight = 30;  // percent; at night (0 is none), and after pressing Down
  int nightWarmth = 100;                 // percent, from white to amber, for both
  bool switchOff = true;                 // the side switch turns it off
  bool mornings = true, evenings = false;  // use busyMinutes on weekdays, 7 to 10 AM and 4 to 7 PM
};
extern Settings settings;

// With `links`, everything, to be stored. Without, for the phone: calendars by name and site only.
std::string settingsJson(const Settings& s, bool links);
// Checks everything before changing anything. A calendar may give "keep", its number in `out`, instead of a link.
// On false, `problem` says what is wrong in words for the person at the phone.
bool readSettings(const std::string& json, Settings& out, std::string& problem);

struct Departure {
  Departure(time_t at, std::string trip = "") : at(at), trip(std::move(trip)) {}
  time_t at;
  std::string trip;  // its id
  bool operator==(const Departure&) const = default;
};

struct Departures {
  std::vector<Departure> times;       // live, in order
  std::vector<std::string> canceled;  // trips that will not stop here
  std::vector<std::string> gone;      // trips that had a live time until they passed
  time_t fetched = 0;                 // 0: never
  std::vector<Departure> timetable;   // in order
  time_t timetableFetched = 0;        // only when it was asked for by itself
  bool seenLive = false;              // there have been live times since it started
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

// False, leaving the result alone, when the text is not a valid answer.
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

std::string weatherUrl();
// The clock's rule for a time zone's name, such as "EST5EDT,M3.2.0,M11.1.0" for America/New_York. Null: no such zone.
const char* clockRule(const std::string& zone);

// Buses, ferries and regional trains often run without a live time until they set off, so the timetable fills the gaps
// between the live ones. A subway's or tram's live times are complete as far as they go, so its timetable starts after.
bool fillsGaps(const LineConfig& l);
struct ToGo {
  int minutes;
  bool scheduled;  // from the timetable
  operator int() const { return minutes; }
};
// The departures that can still be reached on foot. Empty when the data is too old to trust.
std::vector<ToGo> minutesToGo(const Model& m, int line);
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
// Minutes to wait after this many failures in a row: 1, 2, 4, 8, 16, but never longer than the usual interval.
int retryMinutes(int failures, int usual);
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
// How to join the reader's own setup network: a QR code, and the same in words.
void drawSetup(Canvas& c, const std::string& network, const std::string& password, const std::string& message);
// Where to find the phone page: a QR code that opens it, and the same in words.
void drawPhone(Canvas& c, const std::string& address, const std::string& code);
void drawMessage(Canvas& c, const std::string& title, const std::string& detail);
std::string clockText(time_t t);

}  // namespace dash
