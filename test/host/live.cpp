// "live urls" prints the addresses the Picco asks for; "live draw" reads the answers and draws the screen.
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iterator>

#include "../../lib/dash/dash.h"
using namespace dash;
static std::string file(const std::string& n) {
  std::ifstream f("build/live_" + n, std::ios::binary);
  return {std::istreambuf_iterator<char>(f), {}};
}
int main(int argc, char** argv) {
#ifdef _WIN32
  _putenv("TZ=EST5EDT"); _tzset();
#else
  setenv("TZ", kTimeZone, 1); tzset();
#endif
  Model m;
  m.now = time(nullptr);
  if (argc > 1 && !strcmp(argv[1], "urls")) {
    printf("alerts %s\nweather %s\n", alertsUrl().c_str(), weatherUrl().c_str());
    for (int i = 0; i < (int)settings.lines.size(); i++)
      printf("p%d %s\ns%d %s\n", i, predictionsUrl(settings.lines[i]).c_str(), i, schedulesUrl(settings.lines[i], m.now).c_str());
    return 0;
  }
  m.alertsFetched = parseAlerts(file("alerts"), m.now, m.alerts) ? m.now : 0;
  m.weather.fetched = parseWeather(file("weather"), m.weather) ? m.now : 0;
  printf("alerts %s, weather %s\n", m.alertsFetched ? "ok" : "BAD", m.weather.fetched ? "ok" : "BAD");
  for (int i = 0; i < (int)settings.lines.size(); i++) {
    Departures& d = m.lines[i];
    const bool ok = parsePredictions(file("p" + std::to_string(i)), d);
    d.fetched = m.now;
    const size_t live = d.times.size(), canceled = d.canceled.size();
    bool timetable = true;
    if (minutesToGo(m, i).empty()) timetable = parseSchedules(file("s" + std::to_string(i)), d);
    printf("%s %s: %zu live, %zu canceled%s, minutes:", settings.lines[i].badge.c_str(), ok && timetable ? "ok" : "BAD", live, canceled, d.scheduled ? ", timetable" : "");
    for (int n : minutesToGo(m, i)) printf(" %d", n);
    puts("");
  }
  for (const Alert& a : m.alerts) printf("alert %s %d lines %d stops %d: %s\n", a.effect.c_str(), a.severity, a.lines, a.stops, alertDetail(a).c_str());
  std::ofstream dump("build/live_events.txt");
  for (int i = 2; i < argc; i++) {
    m.calendars.push_back({argv[i], ""});
    CalendarReader r(m.now, i - 2);
    const std::string ics = file("cal" + std::to_string(i - 2));
    for (size_t at = 0; at < ics.size(); at += 4096) r.feed(ics.data() + at, std::min<size_t>(4096, ics.size() - at));
    const bool ok = r.finish(m.events);
    printf("calendar %s %s: %s\n", argv[i], ok ? "ok" : "BAD", r.report().c_str());
    m.calendarsFetched = m.now;
  }
  for (const auto& e : m.events)
    dump << m.calendars[e.calendar].label << '\t' << e.start << '\t' << e.end << '\t' << e.allDay() << '\t' << e.title << '\n';
  static uint8_t fb[Canvas::BYTES];
  Canvas c(fb);
  const Screen s = screenFor(m);
  if (s == Screen::Main) drawMain(c, m); else if (s == Screen::Trouble) drawTrouble(c, m); else drawNight(c, m);
  const auto save = [&](const char* name) {
    std::ofstream f(name, std::ios::binary);
    f << "P4\n800 480\n";
    for (uint8_t b : fb) f.put(static_cast<char>(~b));
  };
  save("build/live.pbm");
  drawCalendar(c, m);
  save("build/live_calendar.pbm");
}
