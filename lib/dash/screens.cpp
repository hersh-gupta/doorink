#include <algorithm>
#include <cstdio>

#include "util.h"

extern "C" {
#include <qrcode.h>
}

namespace dash {
namespace {

constexpr const char* kDays[] = {"Sunday", "Monday", "Tuesday", "Wednesday", "Thursday", "Friday", "Saturday"};
constexpr const char* kMonths[] = {"January", "February", "March",     "April",   "May",      "June",
                                   "July",    "August",   "September", "October", "November", "December"};

std::string degrees(int v) { return std::to_string(v) + "°"; }

bool fresh(const Model& m) {
  return m.now && m.weather.fetched && m.now - m.weather.fetched < 3 * 3600;
}

// The forecast for the day `ahead` days from now, or null.
const Day* dayAhead(const Model& m, int ahead) {
  if (!m.now) return nullptr;
  struct tm want = localTime(m.now);
  want.tm_hour = 12, want.tm_min = want.tm_sec = 0, want.tm_isdst = -1;
  want.tm_mday += ahead;
  const time_t noon = mktime(&want);
  for (const Day& d : m.weather.days)
    if (noon >= d.date && noon < d.date + 86400) return &d;
  return nullptr;
}

void badge(Canvas& c, const LineConfig& l, int x, int y, int w, int h, const Font& f, bool black = true) {
  if (l.kind == "bus") c.pill(x, y, w, h, black); else c.rect(x, y, w, h, black);
  c.textCenter(Canvas::fit({&f, &B48, &B42, &B34, &T28}, l.badge, w - 16), x + w / 2, y + h / 2, l.badge, !black);
}

// Returns the number's left edge.
int bigMinutes(Canvas& c, const std::vector<ToGo>& mins, const Font& f, const Font& small, int right, int cy, int maxW) {
  const std::string s = mins.empty() ? "–" : mins[0] > 99 ? "99+" : std::to_string(mins[0]);
  const Font& fits = Canvas::fit({&f, &small}, s, maxW, -4);
  c.textRight(fits, right, cy, s, true, -4);
  return right - Canvas::width(fits, s, -4);
}

// Where a line goes: smaller before it is cut short.
void destination(Canvas& c, const std::string& name, int x, int cy, int room) {
  const Font& f = Canvas::fit({&B34, &T28}, name, room);
  c.text(f, x, cy, Canvas::ellipsize(f, name, room));
}

// A small battery with its percentage, ending at `right`. While plugged in it shows a bolt instead of the level.
// Returns its left edge.
int batteryMark(Canvas& c, const Model& m, int right, int cy, bool black = true) {
  if (m.battery < 0) return right;
  const std::string s = std::to_string(m.battery) + "%";
  c.textRight(T28, right, cy, s, black);
  constexpr int w = 46, h = 24;
  const int x = right - Canvas::width(T28, s) - 12 - w - 4, y = cy - h / 2;
  c.rect(x, y, w, h, black);
  c.rect(x + 3, y + 3, w - 6, h - 6, !black);
  c.rect(x + w, cy - 5, 4, 10, black);
  if (m.plugged) {
    for (int i = 0; i < 8; i++) {
      c.rect(x + 25 - i, cy - 8 + i, 1 + i, 1, black);
      c.rect(x + 21, cy + 7 - i, 1 + i, 1, black);
    }
  } else {
    c.rect(x + 5, y + 5, std::max(1, (w - 10) * m.battery / 100), h - 10, black);
  }
  return x;
}

std::string label(const Model& m, const cal::Occurrence& e) {
  return e.calendar < m.calendars.size() ? m.calendars[e.calendar].label : "";
}

// The title without a leading emoji or gap. The font has Latin letters only, so a title in another alphabet would be
// blank: that shows as "Event".
std::string title(const cal::Occurrence& e) {
  std::string t = e.title;
  while (!t.empty()) {
    size_t n = 1;
    while (n < t.size() && (static_cast<uint8_t>(t[n]) & 0xC0) == 0x80) n++;
    if (t[0] != ' ' && Canvas::width(T34, t.substr(0, n)) > 0) return t;
    t.erase(0, n);
  }
  return "Event";
}

struct Note { std::string title, detail; };

bool among(const std::string& effect, std::initializer_list<const char*> effects) {
  return std::any_of(effects.begin(), effects.end(), [&](const char* e) { return effect == e; });
}

// Changes to the service itself, and to one stop only when it is ours.
bool changes(const Alert& a, int line) {
  return among(a.effect, {"DETOUR", "SNOW_ROUTE", "SCHEDULE_CHANGE", "SERVICE_CHANGE"}) ||
         (a.stops & 1 << line && among(a.effect, {"STOP_CLOSURE", "STATION_CLOSURE", "DOCK_CLOSURE", "STOP_MOVE", "STOP_MOVED"}));
}

bool wanted(const Alert& a, int line) {
  if (!settings.lines[line].alerts || !(a.lines & 1 << line)) return false;
  if (among(a.effect, {"DELAY", "SHUTTLE", "SUSPENSION", "NO_SERVICE", "CANCELLATION"})) return settings.alertTrouble;
  return settings.alertChanges && changes(a, line);
}

bool planned(const Alert& a, int line) {
  return a.lines & 1 << line && (among(a.effect, {"SHUTTLE", "SUSPENSION", "NO_SERVICE"}) || changes(a, line));
}

// The two lines of words beside the clock: whatever most deserves saying.
Note note(const Model& m) {
  if (!m.hasWifi) return {"No Wi-Fi", "Hold the power button"};
  if (!m.now) return {"Connecting", "Getting the time"};
  if (m.battery >= 0 && m.battery <= 15 && !m.plugged)
    return {"Battery " + std::to_string(m.battery) + "%", "Plug me in soon"};
  const time_t last = std::max(m.alertsFetched, m.weather.fetched);
  if (m.now - last > 60 * 60) return {"Not updating", last ? "Since " + clockText(last) : "Check the Wi-Fi"};
  for (size_t i = 0; i < settings.lines.size(); i++) {
    const LineConfig& l = settings.lines[i];
    for (const Alert& a : m.alerts)
      // A detour that has run for weeks is no longer news.
      if (wanted(a, i) && m.now - a.start < 14 * 86400) return {l.badge + ": " + alertTitle(a, l), alertDetail(a)};
  }
  // Planned work and broken elevators can last for days, so they take turns with the next event, a minute each.
  std::vector<Note> turns;
  if (m.now - m.noticesFetched < 6 * 3600) {
    for (size_t i = 0; i < settings.lines.size() && turns.size() < 2; i++) {
      const LineConfig& l = settings.lines[i];
      if (!l.alerts) continue;
      for (const Alert& a : m.planned)
        if (settings.alertPlanned && a.start > m.now && planned(a, i))
          turns.push_back({l.badge + " " + std::string(kDays[localTime(a.start).tm_wday]).substr(0, 3) + ": " + alertTitle(a, l), alertDetail(a)});
      for (const Alert& a : m.access)
        if (settings.alertAccess && a.stops & 1 << i) turns.push_back({l.badge + ": " + alertTitle(a, l), alertDetail(a)});
    }
  }
  if (const size_t turn = m.now / 60 % (std::min<size_t>(turns.size(), 2) + 1)) return turns[turn - 1];
  if (const cal::Occurrence* e = nextEvent(m)) {
    const bool today = e->start < (wallTime(m.now) / 86400 + 1) * 86400;
    const std::string when = e->allDay() ? (today ? "Today" : "Tomorrow") : (today ? "" : "Tomorrow ") + eventTime(*e);
    return {when + ", " + label(m, *e), title(*e)};
  }
  const struct tm t = localTime(m.now);
  return {kDays[t.tm_wday], std::string(kMonths[t.tm_mon]) + " " + std::to_string(t.tm_mday)};
}

void transitRow(Canvas& c, const Model& m, int line, int top) {
  const LineConfig& l = settings.lines[line];
  const int cy = top + 71;
  badge(c, l, 28, top + 18, 100, 64, B42);
  const std::vector<ToGo> mins = minutesToGo(m, line);
  const int left = bigMinutes(c, mins, N162, N92, 408, cy, 210);
  destination(c, l.dest, 28, top + 107, std::max(184, left - 28 - 18));
  if (mins.empty()) return;
  c.text(T28, 428, top + 33, mins[0].scheduled ? "sched" : "min");
  if (mins.size() < 2 || mins[1] > 99) return;
  c.text(T28, 428, top + 64, mins[1].scheduled && !mins[0].scheduled ? "sched" : "then");
  c.text(B48, 428, top + 103, std::to_string(mins[1]));
}

void qrCode(Canvas& c, const std::string& code) {
  uint8_t modules[256];
  QRCode qr;
  constexpr int kVersion = 4, kDot = 9;
  static_assert((4 * kVersion + 17) * (4 * kVersion + 17) / 8 + 1 <= sizeof modules);
  if (!qrcode_initText(&qr, modules, kVersion, ECC_MEDIUM, code.c_str())) {
    for (int y = 0; y < qr.size; y++)
      for (int x = 0; x < qr.size; x++)
        if (qrcode_getModule(&qr, x, y)) c.rect(36 + x * kDot, 136 + y * kDot, kDot, kDot);
  }
}

}  // namespace

Screen screenFor(const Model& m) {
  if (isNight(m.now)) return Screen::Night;
  return troubleLine(m) >= 0 ? Screen::Trouble : Screen::Main;
}

void drawMain(Canvas& c, const Model& m) {
  c.clear();
  transitRow(c, m, 0, 0);
  transitRow(c, m, 1, 146);
  c.rect(0, 142, 520, 4);
  c.rect(516, 0, 4, 292);

  const bool ok = fresh(m);
  if (ok) c.icon(weatherIcon(m.weather.code, m.weather.isDay), 94, 613, 58);
  const std::string temp = ok ? degrees(m.weather.temp) : "–";
  c.textCenter(Canvas::fit({&N146, &N92}, temp, 262, -4), 662, 170, temp, true, -4);
  if (ok) c.textCenter(B34, 660, 261, "Feels " + degrees(m.weather.feels));

  c.rect(0, 292, 800, 4);
  for (int i = 0; i < 3; i++) {
    const int x = i * 267, w = 266;
    if (i) c.rect(x, 296, 2, 82);
    const Day* d = ok ? dayAhead(m, i + 1) : nullptr;
    if (!d) continue;
    const std::string name = std::string(kDays[localTime(d->date + 43200).tm_wday]).substr(0, 3), high = degrees(d->high);
    const int bare = Canvas::width(B34, name) + 56 + Canvas::width(N54, high, -1), gap = bare > 230 ? 3 : 9;
    const int used = bare + 2 * gap;
    int at = x + (w - used) / 2 + 1;
    at = c.text(B34, at, 337, name) + gap;
    c.icon(weatherIcon(d->code, true), 56, at, 337);
    c.text(N54, at + 56 + gap, 337, high, true, -1);
  }

  c.rect(0, 378, 800, 102);
  const int left = m.now ? c.text(N92, 28, 429, clockText(m.now), false, -3) + 30 : 28;
  const Note n = note(m);
  const int room = 800 - 28 - left;
  const int mark = batteryMark(c, m, 772, 409, false);
  c.text(B34, left, 409, Canvas::ellipsize(B34, n.title, mark - 16 - left), false);
  c.text(T34, left, 449, Canvas::ellipsize(T34, n.detail, room), false);
}

void drawTrouble(Canvas& c, const Model& m) {
  c.clear();
  const Alert* a = nullptr;
  const int bad = troubleLine(m, &a);
  if (bad < 0) return drawMain(c, m);
  c.rect(0, 0, 800, 190);
  const LineConfig& down = settings.lines[bad];
  badge(c, down, 28, 35, 120, 120, B66, false);
  const std::string title = alertTitle(*a, down), detail = alertDetail(*a);
  c.text(Canvas::fit({&B66, &B48, &B42}, title, 598), 174, 75, title, false);
  const Font& f = Canvas::fit({&T34, &T28}, detail, 598);
  c.text(f, 174, 132, Canvas::ellipsize(f, detail, 598), false);

  int x = 0;
  for (int i = 0; i < static_cast<int>(settings.lines.size()); i++) {
    if (i == bad) continue;
    const LineConfig& l = settings.lines[i];
    if (x) c.rect(398, 190, 4, 180);
    badge(c, l, x + 28, 222, 100, 68, B42);
    destination(c, l.dest, x + 28, 335, 250);
    const std::vector<ToGo> mins = minutesToGo(m, i);
    if (!mins.empty()) c.textRight(T28, x + 372, 335, mins[0].scheduled ? "sched" : "min");
    bigMinutes(c, mins, N132, N92, x + 372, 256, 228);
    x = 400;
  }
  c.rect(0, 370, 800, 4);
  c.text(N92, 28, 427, clockText(m.now), true, -3);
  batteryMark(c, m, 450, 427);
  if (fresh(m)) {
    const std::string t = degrees(m.weather.temp);
    c.textRight(N92, 772, 427, t, true, -3);
    c.icon(weatherIcon(m.weather.code, m.weather.isDay), 80, 772 - Canvas::width(N92, t, -3) - 98, 427);
  }
}

void drawNight(Canvas& c, const Model& m) {
  c.clear();
  c.textCenter(N268, 400, 160, clockText(m.now), true, -9);  // night is only known once the clock is set
  batteryMark(c, m, 530, 350);
  const int ahead = localTime(m.now).tm_hour < 12 ? 0 : 1;  // after midnight the day ahead is today
  const Day* d = m.now - m.weather.fetched < 6 * 3600 ? dayAhead(m, ahead) : nullptr;
  if (d) {
    c.icon(weatherIcon(d->code, true), 94, 36, 382);
    c.text(T34, 150, 350, ahead ? "Tomorrow" : "Today");
    const int x = c.text(N68, 150, 408, degrees(d->high), true, -2);
    c.text(B42, x + 14, 416, degrees(d->low));
  }
  if (const cal::Occurrence* e = firstEventOn(m, ahead)) {
    c.textRight(T34, 764, 350, Canvas::ellipsize(T34, eventTime(*e) + ", " + label(m, *e), 214));
    const Font& f = Canvas::fit({&B48, &B42, &B34}, title(*e), 330);
    c.textRight(f, 764, 408, Canvas::ellipsize(f, title(*e), 330));
    return;
  }
  const struct tm t = localTime(m.now);
  c.textRight(T34, 764, 350, kDays[t.tm_wday]);
  c.textRight(B48, 764, 408, std::string(kMonths[t.tm_mon]).substr(0, 3) + " " + std::to_string(t.tm_mday));
}

std::string clockText(time_t t) {
  const struct tm l = localTime(t);
  return clockFace(l.tm_hour, l.tm_min);
}

void drawCalendar(Canvas& c, const Model& m) {
  c.clear();
  const int64_t now = m.now ? wallTime(m.now) : 0;
  const int32_t today = now / 86400;
  constexpr int kRow = 66, kRows = 6;
  int row = 0;
  int32_t lastDay = -1;
  for (const cal::Occurrence& e : m.events) {
    if (!now || row == kRows) break;
    if (std::max(e.end, e.start + 1) <= now) continue;
    const int32_t day = std::max<int32_t>(e.start / 86400, today);  // one that began earlier is listed under today
    const int top = row * kRow, cy = top + 34;
    if (row) c.rect(0, top - (day == lastDay ? 0 : 2), 800, day == lastDay ? 2 : 4);
    if (day != lastDay) {
      int y, mo, d;
      cal::civilFromDays(day, y, mo, d);
      const std::string name = day == today ? "Today"
                               : day < today + 7 ? std::string(kDays[(day + 4) % 7]).substr(0, 3)
                                                 : std::string(kMonths[mo - 1]).substr(0, 3) + " " + std::to_string(d);
      c.text(B34, 24, cy, name);
      lastDay = day;
    }
    // A night shift that began yesterday shows when it ends.
    const bool began = !e.allDay() && e.start < today * int64_t{86400};
    const bool allDay = e.allDay() || (began && e.end >= (today + 1) * int64_t{86400});
    if (allDay || began) c.textRight(T28, 250, cy, allDay ? "All day" : "to " + eventTime(cal::Occurrence{.start = e.end}));
    else c.textRight(B34, 250, cy, eventTime(e));
    const std::string who = Canvas::ellipsize(T28, label(m, e), 98);
    const int w = Canvas::width(T28, who) + 24, x = 776 - w;
    const bool solid = e.calendar > 0;
    c.rect(x, cy - 20, w, 40);
    if (!solid) c.rect(x + 3, cy - 17, w - 6, 34, false);
    c.text(T28, x + 12, cy, who, !solid);
    c.text(T34, 268, cy, Canvas::ellipsize(T34, title(e), x - 16 - 268));
    row++;
  }
  if (!row) {
    c.textCenter(B42, 400, 170, m.calendars.empty() ? "No calendars yet" : m.calendarsFetched ? "Nothing planned" : "Not loaded yet");
    if (m.calendarsFetched) c.textCenter(T34, 400, 230, "in the next two weeks");
  }
  c.rect(0, 396, 800, 84);
  if (m.now) c.text(N68, 24, 438, clockText(m.now), false, -2);
  if (m.calendarsFetched) c.text(T28, 230, 438, "Updated " + (wallTime(m.calendarsFetched) / 86400 == today ? clockText(m.calendarsFetched)
                                                                        : std::string(kDays[localTime(m.calendarsFetched).tm_wday])), false);
  batteryMark(c, m, 776, 438, false);
}

void drawStatus(Canvas& c, const Status& s) {
  c.clear();
  c.rect(0, 0, 800, 90);
  c.text(B48, 28, 46, "Doorink", false);
  c.textRight(T34, 772, 46, DOORINK_STAGE " " DOORINK_VERSION, false);
  int y = 135;
  const auto row = [&](const char* name, const std::string& value) {
    c.text(T34, 28, y, name);
    c.text(B34, 270, y, Canvas::ellipsize(B34, value, 502));
    y += 62;
  };
  row("Battery", s.battery < 0 ? "Unknown" : std::to_string(s.battery) + "%" + (s.plugged ? ", plugged in" : ""));
  if (s.startPercent >= 0) {
    const long h = s.unpluggedMinutes / 60;
    const std::string time = h >= 48 ? std::to_string(h / 24) + " days " + std::to_string(h % 24) + " h"
                                     : std::to_string(h) + " h " + std::to_string(s.unpluggedMinutes % 60) + " min";
    row(s.plugged ? "Last run" : "Unplugged", time + ", from " + std::to_string(s.startPercent) + "%");
  }
  row("Wi-Fi", s.wifi.empty() ? "Not set up" : s.wifi);
  row("Updated", s.updated);
  c.rect(0, 396, 800, 4);
  c.text(T34, 28, 440, "Up: phone page     Down: Wi-Fi");
}

void drawSetup(Canvas& c, const std::string& network, const std::string& password, const std::string& message) {
  c.clear();
  c.rect(0, 0, 800, 90);
  c.text(B48, 28, 46, message, false);
  // Phones read this as "join this network".
  qrCode(c, "WIFI:T:WPA;S:" + network + ";P:" + password + ";;");
  c.text(B34, 380, 140, "1. Scan to join");
  c.text(T28, 380, 182, "Network: " + network);
  c.text(T28, 380, 218, "Password: " + password);
  c.text(B34, 380, 290, "2. Pick your Wi-Fi");
  c.text(T28, 380, 332, "A page opens by itself.");
  c.text(T28, 380, 368, "If not: 192.168.4.1");
  c.text(T28, 380, 440, "Closes after 5 minutes");
}

void drawPhone(Canvas& c, const std::string& address, const std::string& code) {
  c.clear();
  c.rect(0, 0, 800, 90);
  c.text(B48, 28, 46, "Phone page", false);
  qrCode(c, "http://" + address + "/#" + code);  // the part after # opens the page without typing the code
  c.text(B34, 380, 140, "Scan with your phone");
  c.text(T28, 380, 182, "on your home Wi-Fi, or type");
  c.text(B34, 380, 222, address);
  c.text(T28, 380, 290, "Code, if it asks");
  c.text(B66, 380, 342, code);
  c.text(T28, 380, 414, "Closes after 5 idle minutes,");
  c.text(T28, 380, 448, "or press the power button");
}

void drawMessage(Canvas& c, const std::string& title, const std::string& detail) {
  c.clear();
  c.textCenter(Canvas::fit({&B66, &B48}, title, 744), 400, 200, title);
  c.textCenter(T34, 400, 280, detail);
}

Icon weatherIcon(int code, bool isDay) {  // WMO weather codes
  if (code <= 1) return isDay ? Icon::Sun : Icon::Moon;
  if (code == 2) return isDay ? Icon::Partly : Icon::Cloud;
  if (code == 3) return Icon::Cloud;
  if (code <= 48) return Icon::Fog;
  if (code <= 57) return Icon::Drizzle;
  if (code <= 67) return Icon::Rain;
  if (code <= 77) return Icon::Snow;
  if (code <= 82) return Icon::Rain;
  if (code <= 86) return Icon::Snow;
  return Icon::Storm;
}

}  // namespace dash
