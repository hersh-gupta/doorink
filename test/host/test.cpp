// Runs on a PC: checks the parsing and rules on feed answers, and draws every screen to build/*.pbm.
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iterator>

#include "../../lib/dash/mbta.h"
#include "../../lib/dash/phone.h"
#include "../../lib/dash/transit.h"
using namespace dash;

static int failures = 0;
#define CHECK(x) do { if (!(x)) { failures++; printf("FAILED line %d: %s\n", __LINE__, #x); } } while (0)
#define SAME(a, b) do { const std::string A = a, B = b; if (A != B) { failures++; printf("FAILED line %d: \"%s\" is not \"%s\"\n", __LINE__, A.c_str(), B.c_str()); } } while (0)

static std::string file(const char* name) {
  std::ifstream f(std::string("test/fixtures/") + name, std::ios::binary);
  return {std::istreambuf_iterator<char>(f), {}};
}
static time_t at(const char* iso) { return parseTime(iso); }

static uint8_t fb[Canvas::BYTES];
static void save(const char* name, bool inverted = false) {
  std::ofstream f(std::string("build/") + name + ".pbm", std::ios::binary);
  f << "P4\n800 480\n";
  for (uint8_t b : fb) f.put(static_cast<char>(inverted ? b : ~b));
}
static void draw(const char* name, const Model& m, Screen want) {
  const Screen s = screenFor(m);
  if (s != want) { failures++; printf("FAILED %s: wrong screen\n", name); }
  Canvas c(fb);
  if (s == Screen::Main) drawMain(c, m); else if (s == Screen::Trouble) drawTrouble(c, m); else drawNight(c, m);
  if (c.clipped) { failures++; printf("FAILED %s: %d pixels off the screen\n", name, c.clipped); }
  save(name, s == Screen::Night);
}

int main() {
  setvbuf(stdout, nullptr, _IONBF, 0);  // so that a crash does not swallow what failed before it
#ifdef _WIN32
  _putenv("TZ=EST5EDT"); _tzset();
#else
  setenv("TZ", clockRule("America/New_York"), 1); tzset();
#endif
  // Times
  CHECK(at("1970-01-01T00:00:00Z") == 0);
  CHECK(at("2026-12-25T14:44:12-05:00") == 1798227852);
  CHECK(at("2026-07-04T00:00:00-04:00") == 1783137600);
  CHECK(at("") == 0 && at("nonsense") == 0 && parseTime(nullptr) == 0);

  const time_t now = at("2026-12-25T14:44:07-05:00");
  Model m;
  m.now = now;
  m.battery = 80;

  // Orange Line at 2:44 PM on December 25: every live train was marked "skipped".
  Departures& ol = m.lines[0];
  CHECK(parsePredictions(file("orange_skipped.json"), ol));
  CHECK(ol.times.empty() && ol.canceled.size() == 2);
  // The timetable stands in, without the canceled trips.
  CHECK(parseSchedules(R"({"data":[
    {"attributes":{"departure_time":"2026-12-25T14:52:00-05:00"},"relationships":{"trip":{"data":{"id":"90000029"}}}},
    {"attributes":{"departure_time":"2026-12-25T15:03:00-05:00"},"relationships":{"trip":{"data":{"id":"79922981"}}}}]})", ol));
  CHECK(ol.times.empty() && ol.timetable.size() == 2);

  Departures& bus = m.lines[1];
  CHECK(parsePredictions(file("bus1.json"), bus));
  CHECK(bus.times.size() == 6 && bus.canceled.empty());
  CHECK(parsePredictions(file("green.json"), m.lines[2]));
  ol.fetched = bus.fetched = m.lines[2].fetched = m.alertsFetched = m.weather.fetched = now;
  CHECK(minutesToGo(m, 0).size() == 1 && minutesToGo(m, 0)[0] == 18 && minutesToGo(m, 0)[0].scheduled);
  // The bus 5 seconds away cannot be reached with a 4 minute walk.
  CHECK(minutesToGo(m, 1)[0] == 10 && minutesToGo(m, 1)[1] == 21);
  m.now = now + 26 * 60;
  CHECK(minutesToGo(m, 1).empty());  // too old to trust
  m.now = 0;
  CHECK(minutesToGo(m, 1).empty());  // no clock, no countdown
  m.now = now;

  // December 26, 5:14 PM: two buses with no live time yet, between one that just left and the next live one.
  {
    const time_t five = at("2026-12-26T17:14:21-05:00");
    Model g;
    g.now = five;
    Departures& d = g.lines[1];
    d.fetched = five;
    d.times = {{five + 32 * 60 + 16, "c"}, {five + 45 * 60 + 27, "d"}};
    d.timetable = {{five + 5 * 60 + 39, "a"}, {five + 18 * 60 + 39, "b"}, {five + 31 * 60 + 39, "c"}, {five + 44 * 60 + 39, "d"}};
    const auto say = [&](int line = 1) {
      std::string s;
      for (const ToGo& t : minutesToGo(g, line)) s += std::to_string(t.minutes) + (t.scheduled ? "s " : " ");
      return s;
    };
    SAME(say(), "5s 18s 32 45 ");
    draw("main_gap", g, Screen::Main);
    g.alerts = {{"SUSPENSION", "Route 1 is suspended", 9, five, 2, 2}};
    SAME(say(), "32 45 ");
    g.alerts.clear();
    d.canceled = {"b"};
    SAME(say(), "5s 32 45 ");
    d.canceled.clear();
    // The first bus gets a live time, and later leaves two minutes before the timetable says.
    Departures next;
    next.times = {{five + 4 * 60, "a"}, {five + 32 * 60, "c"}};
    carryOver(next, d, five + 60);
    next.fetched = five + 60, g.now = five + 60, d = next;
    SAME(say(), "17s 31 43s ");  // a at 3 minutes is sooner than the walk of 4, and is not shown twice
    Departures later;
    later.times = {{five + 32 * 60, "c"}};
    carryOver(later, d, five + 3 * 60);
    settings.lines[1].walkMinutes = 0;
    later.fetched = five + 3 * 60, g.now = five + 3 * 60, d = later;
    SAME(say(), "15s 29 41s ");
    // One that only lost its live time stays, from the timetable.
    Departures lost;
    carryOver(lost, d, five + 4 * 60);
    lost.fetched = five + 4 * 60, g.now = five + 4 * 60, d = lost;
    SAME(say(), "14s 27s 40s ");
    settings.lines[1].walkMinutes = 4;
    // The subway goes by its live times for as long as there are any.
    g.now = five;
    g.lines[0].fetched = five;
    g.lines[0].times = {{five + 12 * 60, "x"}}, g.lines[0].timetable = {{five + 7 * 60, "y"}, {five + 12 * 60, "x"}};
    SAME(say(0), "12 ");
    g.lines[0].timetable.push_back({five + 20 * 60, "z"});  // after the last live one, the timetable goes on
    SAME(say(0), "12 20s ");
    g.lines[0].timetable.pop_back();
    g.lines[0].times.clear();
    SAME(say(0), "7s 12s ");
    CHECK(fillsGaps(settings.lines[1]) && !fillsGaps(settings.lines[0]) && !fillsGaps(settings.lines[2]));
    LineConfig rail = settings.lines[0];
    rail.mode = "REGIONAL_RAIL";
    CHECK(fillsGaps(rail));
  }

  // Broken answers change nothing.
  Departures before = bus;
  CHECK(!parsePredictions("<html>502</html>", bus) && !parsePredictions("", bus) && !parsePredictions("{\"errors\":[]}", bus));
  CHECK(!parsePredictions(file("bus1.json").substr(0, 900), bus));
  CHECK(bus.times == before.times);
  CHECK(parsePredictions("{\"data\":[]}", before) && before.times.empty());

  // Alerts
  std::vector<Alert> alerts;
  CHECK(parseAlerts(file("alerts.json"), now, alerts));
  for (const Alert& a : alerts) CHECK(a.effect != "SUSPENSION");  // January's closure is not on yet
  CHECK(alerts.size() == 4);
  CHECK(parseAlerts(file("alerts_now.json"), now, m.alerts));
  CHECK(m.alerts.size() == 4);
  CHECK(parseWeather(file("weather.json"), m.weather));
  m.weather.fetched = now;
  CHECK(m.weather.temp == 39 && m.weather.feels == 28 && m.weather.days.size() == 5 && m.weather.days[1].high == 41);

  // Shuttles elsewhere on the line, and no live trains at our stop: take over.
  const Alert* a = nullptr;
  CHECK(troubleLine(m, &a) == 0);
  SAME(alertTitle(*a, settings.lines[0]), "Shuttle buses");
  SAME(alertDetail(*a), "Forest Hills to Stony Brook");
  CHECK(!(a->stops & 1));
  draw("trouble_shuttle", m, Screen::Trouble);

  // Every battery level fits, and an unknown one shows nothing.
  for (int p = -1; p <= 100; p++) {
    Model b = m;
    b.battery = p;
    b.plugged = p % 2;
    Canvas c(fb);
    drawMain(c, b), drawTrouble(c, b), drawNight(c, b);
    CHECK(!c.clipped);
  }

  // The same shuttles while trains still run at our stop: a line of words is enough.
  Model ok = m;
  ok.lines[0].timetable.clear();
  ok.lines[0].times = {now + 2 * 60, now + 6 * 60 + 30, now + 14 * 60 + 5};
  CHECK(minutesToGo(ok, 0)[0] == 6);
  draw("main_alert", ok, Screen::Main);
  Model passing = ok;
  passing.now = now + 15 * 60;  // every fetched train has gone, and no new data has come
  CHECK(minutesToGo(passing, 0).empty() && troubleLine(passing) == -1);
  // Symphony's long closure is not our stop and never shows.
  ok.alerts.erase(std::remove_if(ok.alerts.begin(), ok.alerts.end(), [](const Alert& x) { return x.effect == "SHUTTLE"; }), ok.alerts.end());
  CHECK(ok.alerts.size() == 3);
  draw("main", ok, Screen::Main);
  Model sched = ok;
  sched.lines[0].timetable.swap(sched.lines[0].times);
  sched.plugged = true, sched.battery = 100;
  draw("main_timetable", sched, Screen::Main);

  // Delays
  Model late = ok;
  late.alerts = {{"DELAY", "Orange Line: Delays of more than 30 minutes due to a disabled train at Forest Hills.", 8, now, 1, 0}};
  CHECK(troubleLine(late, &a) == 0);
  SAME(alertTitle(*a, settings.lines[0]), "Delays 30+ min");
  SAME(alertDetail(*a), "Disabled train at Forest Hills");
  draw("trouble_delay", late, Screen::Trouble);
  late.alerts[0].severity = 4;
  late.battery = 9;
  draw("main_short_delay", late, Screen::Main);
  // The bus is the one in trouble.
  late.alerts = {{"SUSPENSION", "Route 1 service is suspended due to severe weather. Use the Orange Line.", 9, now, 2, 2}};
  CHECK(troubleLine(late, &a) == 1);
  SAME(alertTitle(*a, settings.lines[1]), "No buses");
  SAME(alertDetail(*a), "Severe weather");
  draw("trouble_bus", late, Screen::Trouble);
  // Old alerts data must not keep the takeover up.
  late.alertsFetched = now - 26 * 60;
  CHECK(troubleLine(late) == -1);
  SAME(alertDetail({"SUSPENSION", "Green Line: No trains between North Station & Babcock St (B), Kenmore (C & D) & Heath St (E) on January 9 - 10 & 16 - 24.", 7, now, 4, 4}), "North Station to Babcock St (B)");
  SAME(alertDetail({"DETOUR", "Route 1 buses are detoured", 3, now, 2, 2}), "Route 1 buses are detoured");

  // December 25, 3:21 PM: Green Line suspended at our stop, while the timetable still lists trains.
  Model green = ok;
  green.now = at("2026-12-25T15:21:43-05:00");
  CHECK(parsePredictions(file("green_suspended.json"), green.lines[2]) && green.lines[2].times.empty());
  CHECK(parseSchedules(file("green_timetable.json"), green.lines[2]) && !green.lines[2].timetable.empty());
  for (Departures& d : green.lines) d.fetched = green.now;
  green.alerts.clear();
  CHECK(!minutesToGo(green, 2).empty());
  CHECK(parseAlerts(file("alerts_green_suspended.json"), green.now, green.alerts));
  CHECK(minutesToGo(green, 2).empty());

  // Calendars
  {
    SAME(calendarUrl(" webcal://example.com/a.ics\r\n"), "https://example.com/a.ics");
    SAME(calendarUrl("https://example.com/a.ics"), "https://example.com/a.ics");
    CHECK(calendarUrl("http://example.com/a").empty() && calendarUrl("").empty() && calendarUrl("https://a b.com/x").empty());
    const std::string ics = file("calendar.ics");
    std::vector<cal::Occurrence> events;
    CalendarReader whole(now, 0);
    for (size_t i = 0; i < ics.size(); i += 7) whole.feed(ics.data() + i, std::min<size_t>(7, ics.size() - i));  // in crumbs
    CHECK(whole.finish(events));
    std::string all;
    for (const auto& e : events) all += std::to_string(e.start / 86400 - wallTime(now) / 86400) + " " + eventTime(e) + " " + e.title + "|";
    SAME(all, "0 3:30 Coffee with the neighbors|0 7:00 Seven at home, written in UTC|1 10:00 Ten here, nine in Chicago|"
              "2 All day A birthday|3 6:30 Class|");
    // A cut-off download, or a web page, changes nothing.
    for (const std::string& bad : {ics.substr(0, ics.size() - 20), std::string("<html>Sign in</html>"), std::string()}) {
      CalendarReader r(now, 0);
      r.feed(bad.data(), bad.size());
      CHECK(!r.finish(events) && events.size() == 5);
    }
    // Reading one calendar again leaves the other alone.
    CalendarReader second(now, 1), again(now, 0);
    second.feed(ics.data(), ics.size()), again.feed(ics.data(), ics.size());
    CHECK(second.finish(events) && events.size() == 10 && again.finish(events) && events.size() == 10);
    events.erase(std::remove_if(events.begin(), events.end(), [](const auto& e) { return e.calendar == 1 && e.start / 3600 % 24 != 18; }), events.end());

    Model c = ok;
    c.calendars = {{"Home", ""}, {"Work", ""}};
    c.events = events;
    c.calendarsFetched = now;
    const auto title = [&](const char* iso) {
      c.now = at(iso);
      const cal::Occurrence* e = nextEvent(c);
      return e ? std::string(e->title) : std::string("none");
    };
    SAME(title("2026-12-25T14:44:07-05:00"), "Coffee with the neighbors");
    SAME(title("2026-12-25T15:39:00-05:00"), "Coffee with the neighbors");
    SAME(title("2026-12-25T15:41:00-05:00"), "Seven at home, written in UTC");
    SAME(title("2026-12-25T20:00:00-05:00"), "Ten here, nine in Chicago");  // tomorrow's first
    SAME(title("2026-12-27T09:00:00-05:00"), "A birthday");
    SAME(title("2026-12-30T09:00:00-05:00"), "none");
    c.now = now;
    draw("main_event", c, Screen::Main);
    Canvas k(fb);
    drawCalendar(k, c);
    CHECK(!k.clipped); save("calendar");
    c.now = at("2026-12-25T20:00:00-05:00");
    for (Departures& d : c.lines) d.fetched = c.now;
    c.alertsFetched = c.weather.fetched = c.now;
    draw("main_tomorrow", c, Screen::Main);
    c.now = c.weather.fetched = at("2026-12-25T23:40:00-05:00");
    draw("night_event", c, Screen::Night);
    // Something running for days gives way to tomorrow's first event, but not to nothing.
    {
      Model l = c;
      cal::Occurrence block;
      block.flags = cal::Occurrence::kAllDay, block.start = wallTime(now) / 86400 * 86400 - 3 * 86400, block.end = block.start + 4 * 86400;
      snprintf(block.title, sizeof block.title, "Long block");
      l.now = at("2026-12-25T20:00:00-05:00");
      l.events.insert(l.events.begin(), block);
      SAME(std::string(nextEvent(l)->title), "Ten here, nine in Chicago");
      l.events = {block};
      SAME(std::string(nextEvent(l)->title), "Long block");
    }
    // Titles can hold anything. What the font lacks may look plain, but must stay inside the screen.
    for (const char* t : {"\xF0\x9F\x8E\x82 Birthday \xF0\x9F\x8E\x89", "\xE0\xA4\xA6\xE0\xA4\xBF\xE0\xA4\xB5\xE0\xA5\x8D\xE0\xA4\xAF\xE0\xA4\xBE \xE6\x97\xA5\xE6\x9C\xAC", "Caf\xC3\xA9 \xE2\x80\x93 it\xE2\x80\x99s \xE2\x80\x9Cnew\xE2\x80\x9D", "\xF0\x9F", "\xC3", "\xFF\xFE", "", "WWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWW"}) {
      Model o = c;
      o.calendars = {{"Grandparents", ""}, {"Grandparents", ""}};
      for (auto& e : o.events) snprintf(e.title, sizeof e.title, "%s", t);
      static int n = 0;
      const std::string id = std::to_string(n++);
      draw(("odd_night" + id).c_str(), o, Screen::Night);
      o.now = o.weather.fetched = at("2026-12-25T20:00:00-05:00");
      draw(("odd_main" + id).c_str(), o, Screen::Main);
      drawCalendar(k, o);
      CHECK(!k.clipped); save(("odd_calendar" + id).c_str());
    }
    // The longest names and titles, and a page with nothing on it.
    for (auto& e : c.events) snprintf(e.title, sizeof e.title, "%s", "A dinner reservation with an unusually long name é");
    c.calendars = {{"Grandparents", ""}, {"Office calendar", ""}};
    draw("night_long", c, Screen::Night);
    c.now = now;
    drawCalendar(k, c);
    CHECK(!k.clipped); save("calendar_long");
    // An overnight shift, seen after midnight, and a longer trip.
    c.calendars = {{"Home", ""}, {"Work", ""}};
    c.now = at("2026-12-26T01:00:00-05:00");
    const int64_t midnight = wallTime(c.now) / 86400 * 86400;
    cal::Occurrence shift, trip;
    shift.start = midnight - 5 * 3600, shift.end = midnight + 7 * 3600, shift.calendar = 1;
    trip.start = midnight - 30 * 3600, trip.end = midnight + 40 * 3600;
    snprintf(shift.title, sizeof shift.title, "Night shift"), snprintf(trip.title, sizeof trip.title, "Trip");
    c.events = {trip, shift};
    drawCalendar(k, c);
    CHECK(!k.clipped); save("calendar_overnight");
    c.events.clear();
    drawCalendar(k, c);
    CHECK(!k.clipped); save("calendar_empty");
  }

  // Widest and emptiest cases
  Model wide = ok;
  wide.now = at("2026-09-30T12:58:00-04:00");
  for (Departures& d : wide.lines) d.fetched = wide.now, d.times = {wide.now + 88 * 60, wide.now + 98 * 60};
  wide.weather.fetched = wide.alertsFetched = wide.now;
  wide.battery = 100;
  wide.weather.temp = -18, wide.weather.feels = -28, wide.weather.code = 95;
  wide.weather.days.clear();
  for (int i = 0; i < 5; i++) wide.weather.days.push_back({at("2026-09-30T00:00:00-04:00") + i * 86400, 71 + i * 8, 108, -10});
  wide.alerts.clear();
  draw("main_wide", wide, Screen::Main);
  wide.alerts = {{"DELAY", "Orange Line: Delays due to a medical emergency at Massachusetts Avenue and Back Bay stations.", 9, wide.now, 1, 1}};
  draw("trouble_wide", wide, Screen::Trouble);
  Model empty;
  draw("starting", empty, Screen::Main);
  Model lost = ok;
  lost.now = now + 4 * 3600;
  draw("lost_wifi", lost, Screen::Main);

  // Night
  Model night = ok;
  night.now = at("2026-12-25T23:40:00-05:00");
  night.weather.fetched = night.now;
  draw("night", night, Screen::Night);
  night.now = at("2026-12-26T00:28:00-05:00");
  draw("night_after_midnight", night, Screen::Night);
  CHECK(isNight(at("2026-12-25T22:00:00-05:00")) && isNight(at("2026-12-26T05:59:00-05:00")) && !isNight(at("2026-12-26T06:00:00-05:00")));
  CHECK(transitInterval(at("2026-12-28T08:00:00-05:00")) == 3 && transitInterval(at("2026-12-26T08:00:00-05:00")) == 10);
  CHECK(schedulesUrl(settings.lines[0], at("2026-12-26T01:30:00-05:00")).find("2026-12-25&filter%5Bmin_time%5D=25:30") != std::string::npos);

  {
    Canvas c(fb);
    drawStatus(c, {87, false, 100, 1692, "A home network with a very long name", "2:44"});
    CHECK(!c.clipped); save("status");
    drawSetup(c, "Doorink-Setup", "48271593", "Set up Wi-Fi");
    CHECK(!c.clipped); save("setup");
    drawMessage(c, "Battery empty", "Plug me in to carry on");
    CHECK(!c.clipped); save("message");
    // The picture for when it is off covers the whole screen: nothing of the message is left.
    for (const uint8_t before : {0x00, 0xFF, 0x5A}) {
      static uint8_t first[Canvas::BYTES];
      std::fill(std::begin(fb), std::end(fb), before);
      c.picture();
      if (before) CHECK(std::equal(std::begin(fb), std::end(fb), first));
      else std::copy(std::begin(fb), std::end(fb), first);
    }
    CHECK(std::count(std::begin(fb), std::end(fb), 0xFF) > Canvas::BYTES / 2);
    save("off");
  }

  // Settings: what is stored comes back the same, and the phone never gets the links.
  {
    const Settings first = settings;
    Settings s;
    s.calendars = {{"Home", "https://a.example/secret1"}, {"Work", "https://b.example/secret2"}};
    s.evenings = true, s.alertAccess = true, s.weatherMinutes = 60;
    s.lines[1].walkMinutes = 7;
    const std::string stored = settingsJson(s, true);
    Settings back;
    std::string why;
    CHECK(readSettings(stored, back, why));
    SAME(settingsJson(back, true), stored);
    CHECK(settingsJson(s, false).find("secret") == std::string::npos && settingsJson(s, false).find("a.example") != std::string::npos);

    // What the phone sends: one calendar kept, renamed and moved, one new.
    const auto with = [&](std::string from, const std::string& to, std::string json = "") {
      if (json.empty()) json = settingsJson(s, false);
      const size_t p = json.find(from);
      CHECK(p != std::string::npos);
      return json.replace(p, from.size(), to);
    };
    const std::string cals = R"("calendars":[{"label":"Home","keep":0,"site":"a.example"},{"label":"Work","keep":1,"site":"b.example"}])";
    Settings phone = s;
    CHECK(readSettings(with(cals, R"("calendars":[{"label":" Office ","keep":1},{"label":"New","url":"webcal://c.example/x"}])"), phone, why));
    CHECK(phone.calendars.size() == 2 && phone.calendars[0].label == "Office" && phone.calendars[0].url == s.calendars[1].url &&
          phone.calendars[1].url == "https://c.example/x");

    // The place: sent, stored and asked for as it is, also south of the equator and near zero.
    const Settings before = settings;
    settings = Settings();
    CHECK(weatherUrl().find("latitude=42.36&longitude=-71.06&") != std::string::npos);
    CHECK(readSettings(with("\"lat\":4236,\"lon\":-7106", "\"lat\":-5,\"lon\":17909"), phone, why) && phone.place.latitude == -5);
    settings = phone;
    CHECK(weatherUrl().find("latitude=-0.05&longitude=179.09&") != std::string::npos);
    CHECK(weatherUrl().find("&timezone=America%2FNew_York&temperature_unit=fahrenheit") != std::string::npos);
    settings.fahrenheit = false, settings.place.zone = "America/Argentina/Buenos_Aires";
    CHECK(weatherUrl().find("&timezone=America%2FArgentina%2FBuenos_Aires") != std::string::npos && weatherUrl().find("fahrenheit") == std::string::npos);
    CHECK(readSettings(settingsJson(settings, true), phone, why) && !phone.fahrenheit && phone.place == settings.place);
    settings = before;
    // From before the choice: Boston.
    phone.place = {"Elsewhere", 1, 2};
    CHECK(readSettings(with(R"("place":{"name":"Boston, Massachusetts","lat":4236,"lon":-7106,"zone":"America/New_York"},)", "", stored), phone, why) && phone.place == Place());

    // Anything wrong changes nothing.
    phone = s;
    for (const std::string& bad : {std::string(""), std::string("[]"), std::string("{}"), stored.substr(0, stored.size() / 2),
                                   with("\"walk\":7", "\"walk\":61"), with("\"walk\":7", "\"walk\":-1"), with("\"walk\":7", "\"walk\":\"7\""),
                                   with("us-ma-MBTA_place-bbsta", "a\\nb"), with("us-ma-MBTA_place-bbsta", std::string(161, 'x')), with("\"mode\":\"BUS\"", "\"mode\":\"B&x=\""), with("\"badge\":\"OL\"", "\"badge\":\"ABCDE\""), with("America/New_York", "Mars/Base"), with("\"route\":\"us-ma-MBTA_1\"", "\"route\":\"\""), with("\"direction\":0", "\"direction\":2"),
                                   with("Oak Grove", ""), with("Oak Grove", "A name far too long for the screen"), with("\"kind\":\"bus\"", "\"kind\":\"car\""),
                                   with("\"keep\":1", "\"keep\":2"), with("\"keep\":1", "\"url\":\"http://x.example/\""), with("\"label\":\"Home\"", "\"label\":\"\""),
                                   with("\"transit\":10", "\"transit\":0"), with("\"weather\":60", "\"weather\":5"), with("\"start\":22", "\"start\":24"),
                                   with("\"start\":22", "\"start\":6"), with("\"light\":5", "\"light\":101"), with("\"button\":30", "\"button\":0"), with("\"button\":30", "\"button\":101"), with("\"warmth\":100", "\"warmth\":-1"), with("\"end\":6", "\"end\":null"),
                                   with("\"lat\":4236", "\"lat\":9001"), with("\"lon\":-7106", "\"lon\":-18001"), with("\"lat\":4236", "\"lat\":42.36"),
                                   with("\"lat\":4236", "\"lat\":\"1&x=\""), with("Boston, Massachusetts", "")}) {
      why.clear();
      CHECK(!readSettings(bad, phone, why) && !why.empty());
      SAME(settingsJson(phone, true), stored);
    }
    Settings many = s;
    many.lines.push_back(many.lines[0]);
    CHECK(!readSettings(settingsJson(many, true), phone, why));
    many.lines.resize(1);
    CHECK(!readSettings(settingsJson(many, true), phone, why));
    many = s;
    while (many.calendars.size() < 5) many.calendars.push_back(s.calendars[0]);
    CHECK(!readSettings(settingsJson(many, true), phone, why));

    // The page: nothing without the code, and shut after five wrong ones.
    int shown = -1;
    std::string askedFor, reply;
    PhonePage::Reader can;
    can.tryCalendar = [](const std::string& url) { return url == "https://good.example/" ? 3 : -1; };
    can.tryLight = [&](int percent, int warmth) { shown = percent * 1000 + warmth; };
    can.ask = [&](const std::string& url, const std::function<void(const char*, size_t)>& piece) {
      askedFor = url;
      piece(reply.data(), reply.size());
      return !reply.empty();
    };
    PhonePage page(s, "4827", can);
    CHECK(page.handle("/api/settings", "", "").status == 403);
    CHECK(page.handle("/api/save", "0000", stored).status == 403 && !page.saved());
    CHECK(page.handle("/api/settings", "4827", "{}").status == 200);
    SAME(page.handle("/api/calendar", "4827", R"({"url":"webcal://good.example/"})").json, R"({"events":3})");
    CHECK(page.handle("/api/calendar", "4827", R"({"url":"https://bad.example/"})").status == 400);
    CHECK(page.handle("/api/calendar", "4827", R"({"url":"file:///etc"})").status == 400);
    CHECK(page.handle("/api/light", "1111", R"({"light":8,"warmth":75})").status == 403 && shown == -1);
    CHECK(page.handle("/api/light", "4827", R"({"light":8,"warmth":75})").status == 200 && shown == 8075);
    for (const char* bad : {"", "{}", R"({"light":8})", R"({"light":101,"warmth":0})", R"({"light":-1,"warmth":0})", R"({"light":"8","warmth":0})"})
      CHECK(page.handle("/api/light", "4827", bad).status == 400 && shown == 8075);
    CHECK(page.handle("/api/other", "4827", "").status == 404);
    // Looking for stops. Whatever is typed stays inside its own part of the address.
    CHECK(page.handle("/api/stops", "1111", R"({"text":"back bay"})").status == 403 && askedFor.empty());
    CHECK(page.handle("/api/stops", "4827", R"({"text":""})").status == 400 && page.handle("/api/lines", "4827", "{}").status == 400 && askedFor.empty());
    CHECK(page.handle("/api/stops", "4827", R"({"text":"x"})").status == 400);  // no answer
    reply = file("transitous_find.json");
    const std::string stops = page.handle("/api/stops", "4827", R"({"text":"Z\u00fcrich \"&a=b/..","lat":4738,"lon":-854})").json;
    SAME(askedFor, "https://api.transitous.org/api/v1/geocode?type=STOP&placeBias=5&place=47.38,-8.54&text=Z%C3%BCrich%20%22%26a%3Db%2F..");
    CHECK(stops.find(R"("id":"us-ma-MBTA_place-bbsta","name":"Back Bay","area":"Boston, US")") != std::string::npos);
    reply = file("transitous_lines.json");
    const std::string lines = page.handle("/api/lines", "4827", R"({"stop":"us-ma-MBTA_93"})").json;
    CHECK(askedFor.find("&stopId=us-ma-MBTA_93") != std::string::npos);
    CHECK(lines.find(R"("route":"us-ma-MBTA_1","line":"1","mode":"BUS","kind":"bus","badge":"1","direction":0,"stop":"us-ma-MBTA_93","whole":false)") != std::string::npos);
    reply.resize(reply.size() / 2);  // cut off
    CHECK(page.handle("/api/lines", "4827", R"({"stop":"us-ma-MBTA_93"})").status == 400);
    CHECK(page.handle("/api/settings", "4827", "{}").json.find(R"({"reader":{"light":true,"switch":true},"stops":[)") == 0);
    CHECK(page.handle("/api/save", "4827", "{}").status == 400 && !page.saved());
    CHECK(page.handle("/api/save", "4827", settingsJson(s, false)).status == 200 && page.saved());
    SAME(settingsJson(page.settings(), true), stored);
    PhonePage guess(s, "4827", {});
    for (int i = 0; i < 5; i++) CHECK(!guess.locked() && guess.handle("/api/settings", "1111", "").status == 403);
    CHECK(guess.locked() && guess.handle("/api/settings", "4827", "").status == 403);

    // Made-up settings in the format the December 25 version stores, without the night ones: all of it must survive.
    {
      Settings old;
      const std::string before = R"({"stops":[{"badge":"OL","kind":"train","dest":"Oak Grove","route":"Orange","stop":"place-bbsta","name":"Back Bay","direction":1,"walk":8},{"badge":"39","kind":"bus","dest":"Back Bay","route":"39","stop":"178","name":"Boylston St opp Clarendon St","direction":1,"walk":3}],"calendars":[{"label":"Home","url":"https://a.example/1"},{"label":"Work","url":"https://b.example/2"}],"alerts":{"trouble":true,"changes":true,"planned":true,"access":true},"updates":{"transit":15,"busy":3,"weather":30,"calendars":120,"mornings":true,"evenings":true}})";
      CHECK(readSettings(before, old, why));
      CHECK(old.lines.size() == 2 && old.lines[0].walkMinutes == 8 && old.calendars.size() == 2 && old.calendars[1].url == "https://b.example/2" && old.transitMinutes == 15);
      CHECK(old.nightStart == 22 && old.nightEnd == 6 && old.nightLight == 5 && old.nightWarmth == 100 && old.buttonLight == 30);
      CHECK(old.lines[0].alerts && old.lines[1].alerts);
      std::string now = settingsJson(old, true);
      // The stops get the ids they have now, and everything else is as it was.
      for (const char* added : {R"(,"alerts":true,"line":"","mode":"SUBWAY","whole":true,"live":true)", R"(,"alerts":true,"line":"","mode":"BUS","whole":false,"live":true)"}) {
        const size_t p = now.find(added);
        CHECK(p != std::string::npos);
        now.erase(p, strlen(added));
      }
      for (size_t p; (p = now.find("us-ma-MBTA_")) != std::string::npos;) now.erase(p, 11);
      SAME(now.substr(0, before.size() - 1), before.substr(0, before.size() - 1));
      CHECK(old.lines[0].route == "us-ma-MBTA_Orange" && old.lines[1].stop == "us-ma-MBTA_178" && fromMbta(old.lines[1]));
      const std::string again = settingsJson(old, true);
      CHECK(readSettings(again, old, why));
      SAME(settingsJson(old, true), again);  // only once
      for (const auto& [route, mode] : {std::pair{"Green-B", "TRAM"}, {"Mattapan", "TRAM"}, {"CR-Needham", "REGIONAL_RAIL"}, {"Blue", "SUBWAY"}}) {
        LineConfig l;
        l.kind = "train", l.route = route, l.stop = "place-x";
        fromOldSettings(l);
        SAME(l.mode, mode);
      }
    }

    // The Down button's light: on, off again, off by itself after a minute, and also when millis() wraps around.
    settings = Settings();
    for (const uint32_t t : {uint32_t(5000), uint32_t(0xFFFFFFFF - 20000)}) {
      LightButton b;
      b.expire(t);
      CHECK(!b.on && b.nap(t, 45000) == 45000 && lightPercent(false, b) == 0 && lightPercent(true, b) == 5);
      b.press(t);
      CHECK(b.on && lightPercent(false, b) == 30 && lightPercent(true, b) == 30);
      CHECK(b.nap(t + 1000, 45000) == 45000 && b.nap(t + 40000, 45000) == 20000 && b.nap(t + 60000, 45000) == 1);
      b.expire(t + 59999);
      CHECK(b.on);
      b.expire(t + 60000);
      CHECK(!b.on && lightPercent(true, b) == 5);
      b.press(t + 70000), b.press(t + 71000);
      CHECK(!b.on);
      b.press(t + 72000), b.expire(t + 131000);  // a new press gets its own full minute
      CHECK(b.on);
    }

    // The calendar turned off: the links stay, and nothing of them is shown or fetched.
    {
      Settings off = s;
      CHECK(off.calendarOn && off.shownCalendars().size() == 2);
      off.calendarOn = false;
      CHECK(off.shownCalendars().empty());
      Settings kept = s;
      CHECK(readSettings(settingsJson(off, false), kept, why));  // as the phone sends it
      CHECK(!kept.calendarOn && kept.calendars.size() == 2 && kept.calendars[1].url == s.calendars[1].url);
      SAME(settingsJson(kept, true), settingsJson(off, true));
      CHECK(readSettings(with(",\"calendarOn\":true", "", stored), kept, why) && kept.calendarOn);  // from before the choice
      CHECK(s.switchOff && readSettings(with("\"switchOff\":true", "\"switchOff\":false", stored), kept, why) && !kept.switchOff);
      CHECK(readSettings(with(",\"switchOff\":true", "", stored), kept, why) && kept.switchOff);
    }

    // After failures: 1, 2, 4, 8, 16 minutes, but never longer than when all is well.
    CHECK(retryMinutes(1, 10) == 1 && retryMinutes(2, 10) == 2 && retryMinutes(3, 10) == 4 && retryMinutes(4, 10) == 8 && retryMinutes(5, 10) == 10);
    CHECK(retryMinutes(5, 30) == 16 && retryMinutes(9, 30) == 16 && retryMinutes(3, 3) == 3);

    // Night hours: across midnight, within one day, and exactly on the hour.
    settings = Settings();
    const auto nights = [&](int start, int end) {
      settings.nightStart = start, settings.nightEnd = end;
      std::string r;
      for (int h = 0; h < 24; h++) r += isNight(at("2026-12-26T00:00:00-05:00") + h * 3600) ? '#' : '.';
      return r;
    };
    SAME(nights(22, 6), "######................##");
    SAME(nights(23, 7), "#######................#");
    SAME(nights(0, 5), "#####...................");
    SAME(nights(1, 9), ".########...............");
    SAME(nights(21, 0), ".....................###");
    settings.nightStart = 20, settings.nightEnd = 9;
    CHECK(isNight(at("2026-12-26T08:59:59-05:00")) && !isNight(at("2026-12-26T09:00:00-05:00")) && !isNight(at("2026-12-26T19:59:59-05:00")) && !isNight(0));

    // Update times
    settings = s;
    CHECK(transitInterval(at("2026-12-28T17:00:00-05:00")) == 3 && transitInterval(at("2026-12-28T12:00:00-05:00")) == 10);
    CHECK(transitInterval(at("2026-12-26T17:00:00-05:00")) == 10);  // a Saturday
    settings.evenings = false, settings.transitMinutes = 20;
    CHECK(transitInterval(at("2026-12-28T17:00:00-05:00")) == 20);

    // Alert choices
    settings = Settings();
    Model n = ok;
    n.now = now / 120 * 120;  // an even minute: with one notice waiting, the event's or date's turn
    draw("choice_date", n, Screen::Main);
    const std::string date(reinterpret_cast<char*>(fb), sizeof fb);
    const auto looks = [&](const char* name) { draw(name, n, Screen::Main); return std::string(reinterpret_cast<char*>(fb), sizeof fb); };
    n.alerts = {{"DETOUR", "Route 1 detoured due to construction.", 3, now, 2, 2}};
    CHECK(looks("choice_detour") != date);
    settings.alertChanges = false;
    CHECK(looks("choice_detour_off") == date);
    n.alerts = {{"DELAY", "Orange Line: Delays of about 15 minutes due to a disabled train.", 4, now, 1, 0}};
    CHECK(looks("choice_delay") != date);
    settings.alertTrouble = false;
    CHECK(looks("choice_delay_off") == date);
    n.alerts[0].severity = 9;
    CHECK(troubleLine(n) == 0);  // the takeover does not depend on the choices
    // Off for one stop: no words and no takeover for it, while the others keep theirs.
    settings.lines[0].alerts = false;
    CHECK(troubleLine(n) == -1);
    settings.alertTrouble = true;
    CHECK(looks("choice_stop_off") == date);
    n.alerts[0].lines = 3;
    CHECK(troubleLine(n) == 1 && screenFor(n) == Screen::Trouble);
    n.alerts[0].severity = 4;
    CHECK(looks("choice_other_stop") != date);
    n.alerts[0].lines = 4;  
    settings.lines[2].alerts = false;
    CHECK(looks("choice_green_off") == date);
    settings.lines[2].alerts = true;
    CHECK(looks("choice_green_on") != date);
    settings.lines[0].alerts = true;
    n.alerts.clear();

    // Planned work: January 9's closure is news from the 3rd, and is not in force before it starts.
    const time_t jan5 = at("2027-01-05T12:00:00-05:00");
    CHECK(parseAlerts(file("alerts.json"), jan5, n.planned, 7) && n.planned.size() == 1 && n.planned[0].effect == "SUSPENSION" && n.planned[0].lines == 4);
    std::vector<Alert> none;
    CHECK(parseAlerts(file("alerts.json"), at("2027-01-01T12:00:00-05:00"), none, 7) && none.empty());
    CHECK(parseAlerts(file("alerts.json"), at("2027-01-09T12:00:00-05:00"), none, 7) && none.empty());
    const auto on = [&](time_t t) {
      n.now = t, n.alertsFetched = n.noticesFetched = n.weather.fetched = t;
      for (Departures& d : n.lines) d.fetched = t;
    };
    on(jan5);
    const std::string even = looks("planned_even");
    on(jan5 + 60);
    const std::string odd = looks("planned_odd");
    n.planned[0].start = jan5 - 1;  // begun: no longer planned
    CHECK(looks("planned_begun") != odd);
    n.planned[0].start = at("2027-01-09T03:00:00-05:00");
    settings.alertPlanned = false;
    CHECK(looks("planned_off") != odd);
    settings.alertPlanned = true;
    settings.lines[2].alerts = false;
    const std::string quiet = looks("planned_stop_off");
    settings.lines[2].alerts = true;
    CHECK(quiet != odd && looks("planned_stop_on") == odd);

    // Elevators, only at our own stops, and only when asked for.
    settings.alertAccess = true;
    CHECK(parseAlerts(file("elevator.json"), now, n.access) && n.access.size() == 1 && !(n.access[0].stops & 1));
    settings.lines[0].stop = "us-ma-MBTA_place-jaksn";
    CHECK(parseAlerts(file("elevator.json"), now, n.access) && n.access.size() == 1 && n.access[0].stops & 1);
    SAME(alertTitle(n.access[0], settings.lines[0]), "Elevator out");
    SAME(alertDetail(n.access[0]), "Platform to paid lobby");
    n.planned.clear();
    const std::string lift = looks("elevator");
    settings.lines[0].alerts = false;
    CHECK(looks("elevator_off") != lift);
    settings.lines[0].alerts = true;
    looks("elevator");
    CHECK(accessUrl().find("place-jaksn,93,place-prmnl") != std::string::npos);

    // Every badge the page can give, with names as long as it allows, and only two stops.
    for (const char* b : {"OL", "GL", "M", "F", "CR", "SL1", "SLW", "CT3", "34E", "111", "501", "WWWW"}) {
      for (LineConfig& l : settings.lines) l.badge = b, l.dest = "WWWWWWWWWWWWWW";
      Model w = m;
      w.now = now, w.alertsFetched = now;
      for (Departures& d : w.lines) d.times.clear(), d.fetched = now, d.timetable = {now + 88 * 60 + 5, now + 98 * 60 + 5};
      Canvas c(fb);
      drawMain(c, w), drawTrouble(c, w);
      CHECK(!c.clipped); save((std::string("badge_") + b).c_str());
      w.alerts = ok.alerts;
      drawMain(c, w);
      CHECK(!c.clipped); save((std::string("badge_main_") + b).c_str());
    }
    settings = Settings();
    settings.lines.pop_back();
    draw("trouble_two_stops", m, Screen::Trouble);
    settings = first;

    Canvas c(fb);
    drawPhone(c, "192.168.100.200", "4827");
    CHECK(!c.clipped); save("phone");
  }

  // Transitous
  {
    settings = Settings();
    const LineConfig green = settings.lines[2], bus = settings.lines[1];
    SAME(departuresUrl(green, {}), "https://api.transitous.org/api/v5/stoptimes?stopId=us-ma-MBTA_place-prmnl&n=24&mode=TRAM");
    SAME(departuresUrl(bus, {}), "https://api.transitous.org/api/v5/stoptimes?stopId=us-ma-MBTA_93&n=12&window=5400&radius=0&exactRadius=true");

    // A real answer, in crumbs: December 27.
    const std::string real = file("transitous_prudential.json");
    const time_t then = at("2026-12-27T20:00:00Z");
    DepartureReader r(green, 2, then);
    for (size_t i = 0; i < real.size(); i += 11) r.feed(real.data() + i, std::min<size_t>(11, real.size() - i));
    Departures d;
    Notes n;
    CHECK(r.finish(d, n));
    CHECK(d.times.size() + d.timetable.size() >= 4 && !d.times.empty());
    CHECK(std::is_sorted(d.times.begin(), d.times.end(), [](const auto& a, const auto& b) { return a.at < b.at; }));
    CHECK(n.now.empty() && n.planned.empty());  // January 9 is more than a week away
    DepartureReader later(green, 2, at("2027-01-05T12:00:00Z"));
    later.feed(real.data(), real.size());
    CHECK(later.finish(d, n) && n.planned.size() == 1 && n.planned[0].effect == "SUSPENSION" && n.planned[0].lines == 4 && n.planned[0].start == at("2027-01-09T08:00:00Z"));
    SAME(alertTitle(n.planned[0], green), "No trains");
    // Cut off, or not an answer at all: nothing changes.
    for (const std::string& bad : {real.substr(0, real.size() - 3), std::string(), std::string("<html>502 [{]}</html>"), std::string("[}")}) {
      DepartureReader b(green, 2, then);
      b.feed(bad.data(), bad.size());
      Departures same = d;
      CHECK(!b.finish(same, n) && same.times == d.times && n.planned.size() == 1);
    }

    // Made up: one bus on time, one from the timetable, one canceled, and others that are not ours.
    const auto one = [](const char* route, const char* direction, const char* trip, const char* time, const char* more, const char* stop = "Massachusetts Ave @ Newbury St", const char* alerts = "") {
      return std::string(R"({"place":{"name":")") + stop + R"(","departure":")" + time + R"(","alerts":[)" + alerts + R"(]},"mode":"BUS","routeId":")" + route +
             R"(","routeShortName":"1","directionId":")" + direction + R"(","tripId":")" + trip + R"(",)" + more + R"("headsign":"a \"]}{[ b"})";
    };
    const char* live = R"("realTime":true,"cancelled":false,)";
    const std::string shuttle = R"({"effect":"SIGNIFICANT_DELAYS","headerText":"Route 1: Delays of about 25 minutes due to traffic.","impactPeriod":[{"start":"2026-12-27T19:00:00Z"}]})";
    const std::string lift = R"({"effect":"ACCESSIBILITY_ISSUE","effectDetail":"ELEVATOR_CLOSURE","headerText":"Elevator 5 (Lobby to street) unavailable"})";
    const std::string made = R"({"stopTimes":[)" +
        one("us-ma-MBTA_1", "0", "a", "2026-12-27T20:06:00Z", live, "Another stop") + "," +
        one("us-ma-MBTA_1", "0", "a", "2026-12-27T20:07:00Z", live, "Massachusetts Ave @ Newbury St", (shuttle + "," + lift).c_str()) + "," +
        one("us-ma-MBTA_1", "0", "a", "2026-12-27T20:08:00Z", live, "A third stop") + "," +
        one("us-ma-MBTA_1", "1", "b", "2026-12-27T20:09:00Z", live) + "," + one("us-ma-MBTA_66", "0", "c", "2026-12-27T20:10:00Z", R"("routeLongName":"x",)") + "," +
        one("us-ma-MBTA_new1", "0", "d", "2026-12-27T20:20:00Z", R"("realTime":false,)") + "," + one("us-ma-Other_1", "0", "e", "2026-12-27T20:21:00Z", live) + "," +
        one("us-ma-MBTA_new1", "0", "a2", "2026-12-27T20:07:00Z", live) + "," +
        one("us-ma-MBTA_1", "0", "f", "2026-12-27T20:30:00Z", R"("realTime":true,"tripCancelled":true,)") + "," +
        one("us-ma-MBTA_1", "0", "g", "2026-12-27T20:31:00Z", R"("realTime":true,"pickupDropoffType":"NOT_ALLOWED",)") + R"(],"place":{"name":"x"}})";
    // Two have ids that are not the saved one, but the same feed and the line's name, as after a new timetable.
    DepartureReader m1(bus, 1, then);
    m1.feed(made.data(), made.size());
    CHECK(m1.finish(d, n));
    CHECK(d.times.size() == 1 && d.times[0].at == at("2026-12-27T20:07:00Z") && d.canceled == std::vector<std::string>{"f"});
    CHECK(d.timetable.size() == 2 && d.timetable[1].trip == "d");
    CHECK(n.now.size() == 1 && n.now[0].effect == "DELAY" && n.now[0].severity == 6 && n.now[0].lines == 2 && !n.now[0].stops);
    SAME(alertTitle(n.now[0], bus), "Delays 25 min");
    SAME(alertDetail(n.now[0]), "Traffic");
    CHECK(n.access.size() == 1 && n.access[0].stops == 2);
    SAME(alertDetail(n.access[0]), "Lobby to street");

    // Merging: one line's alerts are replaced, and one that two lines share is kept once.
    std::vector<Alert> all = {{"DETOUR", "old", 0, 1, 2, 0}, {"DELAY", "both", 0, 1, 3, 0}};
    mergeAlerts(all, 1, {{"SHUTTLE", "new", 0, 1, 2, 0}});
    CHECK(all.size() == 2 && all[0].header == "both" && all[0].lines == 1 && all[1].header == "new");
    mergeAlerts(all, 1, {{"DELAY", "both", 0, 1, 2, 0}});
    CHECK(all.size() == 1 && all[0].lines == 3);

    // Asking again: a stop without departures of its own is asked for with its neighbors, and more at a busy one.
    Asking ask;
    DepartureReader none(bus, 1, then);
    const std::string nothing = R"({"stopTimes":[]})";
    none.feed(nothing.data(), nothing.size());
    CHECK(none.finish(d, n) && none.askAgain(ask) && ask.whole && ask.entries == 24);
    CHECK(!none.askAgain(ask));  // there are no more to get
    std::string others = R"({"stopTimes":[)";
    for (int i = 0; i < 24; i++) others += (i ? "," : "") + one("us-ma-MBTA_9", "1", "x", "2026-12-27T20:09:00Z", live);
    others += "]}";
    DepartureReader crowd(bus, 1, then);
    crowd.feed(others.data(), others.size());
    CHECK(crowd.askAgain(ask) && ask.entries == 48);

    // A suspension hides the timetable where live times are usual. Where there never are any, it cannot be judged.
    Model q;
    q.now = q.alertsFetched = q.lines[0].fetched = then;
    q.lines[0].timetable = {{then + 1200, "t"}};
    q.alerts = {{"SUSPENSION", "Orange Line: No trains", 0, then, 1, 0}};
    CHECK(minutesToGo(q, 0).empty() && troubleLine(q) == 0);
    settings.lines[0].live = false;
    CHECK(minutesToGo(q, 0).size() == 1 && troubleLine(q) == -1);
    q.lines[0].seenLive = true;
    CHECK(minutesToGo(q, 0).empty() && troubleLine(q) == 0);
    // A delay that does not say how long: the trouble screen while it is news, and words beside the clock after that.
    q.weather = ok.weather, q.weather.fetched = then;
    q.lines[0].times = {then + 600}, q.lines[1].times = {then + 900}, q.lines[2].times = {then + 1200};
    for (Departures& x : q.lines) x.fetched = then;
    q.alerts = {{"DELAY", "Orange Line: Delays due to a disabled train at Ruggles.", 0, then - 600, 1, 0}};
    CHECK(troubleLine(q) == 0);
    SAME(alertTitle(q.alerts[0], settings.lines[0]), "Delays");
    draw("trouble_delay_no_number", q, Screen::Trouble);
    q.alerts[0].start = then - 13 * 3600;
    CHECK(troubleLine(q) == -1);
    draw("main_delay_no_number", q, Screen::Main);
    // Without a start time it counts from when it was first seen, however often it is read again.
    mergeAlerts(q.alerts, 0, {{"DELAY", "Orange Line: Delays due to a disabled train at Ruggles.", 0, then, 1, 0}});
    CHECK(q.alerts.size() == 1 && q.alerts[0].start == then - 13 * 3600);
    q.alerts[0].severity = 3, q.alerts[0].start = then;
    CHECK(troubleLine(q) == -1);  // it says that it is a short one
    q.alerts[0].effect = "SEVERE_DELAY";
    SAME(alertTitle(q.alerts[0], settings.lines[0]), "Severe delays");
    settings = Settings();

    for (const auto& [line, sign] : {std::pair{"Orange Line", "OL"}, {"1", "1"}, {"SL1", "SL1"}, {"C Line", "C"}, {"M41", "M41"}, {"Central", "CEN"}, {"S5", "S5"},
                                     {"Needham Line", "NL"}, {"Providence/Stoughton Line", "PSL"}, {"Green Line E", "GLE"}, {"ä¸", "?"}, {"", "?"}})
      SAME(badgeFor(line), sign);
    for (const char* zone : {"Europe/Berlin", "Asia/Kolkata", "America/New_York", "UTC", "Pacific/Auckland"}) CHECK(clockRule(zone));
    CHECK(!clockRule("") && !clockRule("Europe/") && !clockRule("zzz") && !strcmp(clockRule("Asia/Tokyo"), "JST-9"));

    // The 24-hour clock, at its widest.
    settings.clock24 = true, settings.fahrenheit = false;
    SAME(clockText(at("2026-12-25T00:05:00-05:00")), "0:05");
    SAME(clockText(at("2026-12-25T20:44:00-05:00")), "20:44");
    Model h = ok;
    h.now = at("2026-12-25T20:44:00-05:00");
    for (Departures& x : h.lines) x.fetched = h.now, x.times = {h.now + 9 * 60 + 5, h.now + 22 * 60};
    h.alertsFetched = h.weather.fetched = h.now, h.alerts.clear(), h.weather.temp = -12, h.weather.feels = -20;
    draw("main_24_hours", h, Screen::Main);
    h.alerts = {{"DELAY", "Orange Line: Delays due to a disabled train.", 9, h.now, 1, 1}};
    draw("trouble_24_hours", h, Screen::Trouble);
    h.now = h.weather.fetched = at("2026-12-25T22:44:00-05:00");
    draw("night_24_hours", h, Screen::Night);
    settings = Settings();
  }

  // Other cities, for the pictures in docs/ (tools/gen_shots.py). The lines and signs are real, the times are made up.
  {
    struct Row { const char *badge, *kind, *dest; int first, second; };
    struct City { const char* name; const char* now; bool fahrenheit; int temp, feels, code; Day days[3]; Row rows[2]; };
    const City cities[] = {
        {"city_boston", "2026-12-25T08:12:00-05:00", true, 39, 28, 0, {{0, 3, 41, 30}, {0, 61, 46, 35}, {0, 63, 50, 38}},
         {{"OL", "train", "Oak Grove", 6, 14}, {"1", "bus", "Harvard", 10, 21}}},
        {"city_seattle", "2026-12-25T07:48:00-05:00", true, 48, 43, 61, {{0, 61, 46, 40}, {0, 3, 47, 39}, {0, 63, 44, 38}},
         {{"1", "train", "Federal Way", 3, 11}, {"2", "train", "Lynnwood", 8, 16}}},
        {"city_berlin", "2026-12-25T17:26:00-05:00", false, 4, 1, 3, {{0, 71, 2, -2}, {0, 3, 3, -1}, {0, 0, 5, -3}},
         {{"U2", "train", "Pankow", 4, 9}, {"S7", "train", "Potsdam", 7, 17}}},
        {"city_paris", "2026-12-25T11:05:00-05:00", false, 9, 7, 0, {{0, 3, 10, 5}, {0, 61, 11, 6}, {0, 0, 8, 2}},
         {{"1", "train", "La Défense", 2, 5}, {"72", "bus", "Gare de Lyon", 9, 20}}},
    };
    for (const City& x : cities) {
      settings.fahrenheit = x.fahrenheit, settings.clock24 = !x.fahrenheit;
      Model v = ok;
      v.now = v.weather.fetched = v.alertsFetched = at(x.now), v.alerts.clear(), v.events.clear();
      v.weather.temp = x.temp, v.weather.feels = x.feels, v.weather.code = x.code, v.weather.isDay = true;
      v.weather.days = {ok.weather.days[0]};
      for (const Day& d : x.days) v.weather.days.push_back(d), v.weather.days.back().date = v.weather.days[0].date + 86400 * (v.weather.days.size() - 1);
      for (int i = 0; i < 2; i++) {
        settings.lines[i].badge = x.rows[i].badge, settings.lines[i].dest = x.rows[i].dest, settings.lines[i].kind = x.rows[i].kind;
        v.lines[i] = Departures(), v.lines[i].fetched = v.now;
        v.lines[i].times = {v.now + x.rows[i].first * 60 + 20, v.now + x.rows[i].second * 60 + 20};
      }
      settings.lines[0].walkMinutes = settings.lines[1].walkMinutes = 0;
      draw(x.name, v, Screen::Main);
    }
    settings = Settings();
  }

  // And a made-up household, for the same pictures.
  {
    Model v = ok;
    v.now = v.calendarsFetched = v.alertsFetched = v.weather.fetched = at("2026-12-25T14:44:07-05:00"), v.alerts.clear(), v.events.clear();
    for (Departures& d : v.lines) d.fetched = v.now;
    v.calendars = {{"Home", ""}, {"Work", ""}};
    const auto add = [&](const char* start, int minutes, int calendar, const char* title) {
      cal::Occurrence e;
      e.start = wallTime(at(start)), e.end = e.start + (minutes ? minutes * 60 : 86400), e.calendar = calendar;
      if (!minutes) e.flags = cal::Occurrence::kAllDay;
      snprintf(e.title, sizeof e.title, "%s", title);
      v.events.push_back(e);
    };
    add("2026-12-25T16:30:00-05:00", 60, 0, "Tea next door");
    add("2026-12-26T10:00:00-05:00", 90, 0, "Farmers market");
    add("2026-12-27T00:00:00-05:00", 0, 0, "Sam's birthday");
    add("2026-12-28T09:30:00-05:00", 30, 1, "Team check-in");
    add("2026-12-28T18:30:00-05:00", 60, 0, "Pottery class");
    add("2026-12-30T13:00:00-05:00", 60, 1, "Planning");
    draw("wiki_event", v, Screen::Main);
    Canvas c(fb);
    drawCalendar(c, v);
    CHECK(!c.clipped); save("wiki_calendar");
    drawStatus(c, {87, false, 100, 1692, "Home network", "2:44"});
    CHECK(!c.clipped); save("wiki_status");
  }

  // Turning the picture around twice gives it back.
  Canvas c(fb);
  drawMain(c, ok);
  const std::string once(reinterpret_cast<char*>(fb), sizeof fb);
  c.rotate180();
  CHECK(once != std::string(reinterpret_cast<char*>(fb), sizeof fb));
  c.rotate180();
  CHECK(once == std::string(reinterpret_cast<char*>(fb), sizeof fb));

  printf(failures ? "%d checks failed\n" : "All checks passed\n", failures);
  return failures != 0;
}
