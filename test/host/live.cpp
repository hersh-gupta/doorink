// Asks the real services as the reader does, and draws the screen to build/live.pbm. "live settings.json" uses those
// settings, in the form the phone page saves; without them it uses the first ones. Calendars in them are read too.
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iterator>

#include "../../lib/dash/mbta.h"
#include "../../lib/dash/transit.h"
#include "ask.h"
using namespace dash;

static std::string all(const std::string& url) {
  std::string body;
  return ask(url, [&](const char* data, size_t n) { body.append(data, n); }) ? body : "";
}

int main(int argc, char** argv) {
  if (argc > 1) {
    std::ifstream f(argv[1], std::ios::binary);
    std::string why;
    if (!readSettings({std::istreambuf_iterator<char>(f), {}}, settings, why)) return printf("%s\n", why.c_str()), 1;
  }
  const std::string rule = clockRule(settings.place.zone);
#ifdef _WIN32
  _putenv(("TZ=" + rule.substr(0, rule.find(','))).c_str()), _tzset();  // right in winter; Windows knows only American rules
#else
  setenv("TZ", rule.c_str(), 1), tzset();
#endif
  bool good = true;
  Model m;
  m.now = time(nullptr);
  m.weather.fetched = parseWeather(all(weatherUrl()), m.weather) ? m.now : 0;
  printf("%s, %s: %s, weather %s\n", settings.place.name.c_str(), settings.place.zone.c_str(), clockText(m.now).c_str(),
         m.weather.fetched ? (std::to_string(m.weather.temp) + "°").c_str() : "BAD");
  good = good && m.weather.fetched;
  for (int i = 0; i < static_cast<int>(settings.lines.size()); i++) {
    const LineConfig& l = settings.lines[i];
    Asking asking;
    Departures d;
    Notes notes;
    bool ok = false;
    size_t bytes = 0;
    int asked = 0;
    for (; asked < 3;) {
      asked++;
      DepartureReader r(l, i, m.now);
      ok = ask(departuresUrl(l, asking), [&](const char* data, size_t n) { r.feed(data, n), bytes += n; }) && r.finish(d, notes);
      if (!ok || !r.askAgain(asking)) break;
    }
    good = good && ok;
    d.fetched = m.alertsFetched = m.noticesFetched = m.now;
    m.lines[i] = d;
    mergeAlerts(m.alerts, i, notes.now), mergeAlerts(m.planned, i, notes.planned), mergeAlerts(m.access, i, notes.access);
    const auto minutes = [&] {
      std::string s;
      const std::vector<ToGo> list = minutesToGo(m, i);
      for (size_t k = 0; k < std::min<size_t>(list.size(), 8); k++) s += " " + std::to_string(list[k].minutes) + (list[k].scheduled ? "s" : "");
      return s;
    };
    printf("  %s to %s at %s: %s, asked %d times, %zu KB, %zu live, %zu timetable, %zu canceled:%s\n", l.badge.c_str(), l.dest.c_str(),
           l.name.c_str(), ok ? "ok" : "BAD", asked, bytes / 1024, d.times.size(), d.timetable.size(), d.canceled.size(), minutes().c_str());
#if DOORINK_MBTA
    if (fromMbta(l)) {
      Departures own;
      const bool answered = parsePredictions(all(predictionsUrl(l)), own);
      if (fillsGaps(l) || own.times.empty()) parseSchedules(all(schedulesUrl(l, m.now)), own);
      own.fetched = m.now;
      std::swap(m.lines[i], own);
      printf("     the MBTA itself, %s:%s\n", answered ? "ok" : "BAD", minutes().c_str());
      std::swap(m.lines[i], own);
    }
#endif
  }
  for (const auto& [what, list] : {std::pair{"now", &m.alerts}, {"planned", &m.planned}, {"access", &m.access}})
    for (const Alert& a : *list) printf("  %s: %s %d lines %d stops %d: %s\n", what, a.effect.c_str(), a.severity, a.lines, a.stops, alertDetail(a).c_str());
  m.calendars = settings.shownCalendars();
  for (size_t i = 0; i < m.calendars.size(); i++) {
    CalendarReader r(m.now, i);
    const bool ok = ask(m.calendars[i].url, [&](const char* data, size_t n) { r.feed(data, n); }) && r.finish(m.events);
    printf("  calendar %zu %s: %s\n", i + 1, ok ? "ok" : "BAD", r.report().c_str());
    m.calendarsFetched = m.now;
  }
  static uint8_t fb[Canvas::BYTES];
  Canvas c(fb);
  const Screen s = screenFor(m);
  if (s == Screen::Trouble) drawTrouble(c, m); else drawMain(c, m);  // by day, also at night
  if (c.clipped) printf("  %d pixels off the screen\n", c.clipped), good = false;
  std::ofstream f("build/live.pbm", std::ios::binary);
  f << "P4\n800 480\n";
  for (uint8_t b : fb) f.put(static_cast<char>(~b));
  return !good;
}
