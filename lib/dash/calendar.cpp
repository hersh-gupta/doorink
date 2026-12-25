#include <algorithm>
#include <cstdio>

#include "IcsParser.h"
#include "dash.h"

namespace dash {
namespace {

constexpr int kCapacity = 120;  // events per calendar in the days kept; the nearest win

int32_t offsetAt(int64_t utc, void*) {
  const time_t t = static_cast<time_t>(utc);
  struct tm l{};
#ifdef _WIN32
  localtime_s(&l, &t);
#else
  localtime_r(&t, &l);
#endif
  const int64_t wall = cal::daysFromCivil(l.tm_year + 1900, l.tm_mon + 1, l.tm_mday) * cal::kDay + l.tm_hour * 3600 +
                       l.tm_min * 60 + l.tm_sec;
  return static_cast<int32_t>(wall - utc);
}

}  // namespace

struct CalendarReader::State {
  State(time_t now, uint8_t i)
      : index(i), storage(kCapacity), list(storage.data(), kCapacity),
        parser(list, wallTime(now) / cal::kDay * cal::kDay, kCalendarDays, offsetAt, nullptr, i) {}
  uint8_t index;
  std::vector<cal::Occurrence> storage;
  cal::EventList list;
  cal::IcsParser parser;
};

CalendarReader::CalendarReader(time_t now, uint8_t index) : state_(new State(now, index)) {}
CalendarReader::~CalendarReader() = default;
void CalendarReader::feed(const char* data, size_t length) { state_->parser.feed(data, length); }

bool CalendarReader::finish(std::vector<cal::Occurrence>& events) {
  state_->parser.finish();
  const cal::IcsStats& s = state_->parser.stats();
  if (!s.sawCalendar || !s.sawEnd) return false;  // a login page, or a download that was cut short
  const uint8_t index = state_->index;
  events.erase(std::remove_if(events.begin(), events.end(), [&](const auto& e) { return e.calendar == index; }), events.end());
  events.insert(events.end(), state_->list.data(), state_->list.data() + state_->list.count());
  std::stable_sort(events.begin(), events.end(), [](const auto& a, const auto& b) {
    return a.start != b.start ? a.start < b.start : a.allDay() > b.allDay();
  });
  return true;
}

std::string CalendarReader::report() const {
  const cal::IcsStats& s = state_->parser.stats();
  char b[200];
  snprintf(b, sizeof b, "%u read, %d kept, %d too many, %u without a date, %u bad values, %u long lines, %u unknown zones, %u unknown repeats%s",
           static_cast<unsigned>(s.events), state_->list.count(), state_->list.dropped(), static_cast<unsigned>(s.malformed),
           static_cast<unsigned>(s.badLines), static_cast<unsigned>(s.longLines), static_cast<unsigned>(s.unknownZoneTimes),
           static_cast<unsigned>(s.unsupportedRules), s.sawCalendar && s.sawEnd ? "" : ", NOT WHOLE");
  return b;
}

std::string calendarUrl(const std::string& typed) {
  const size_t a = typed.find_first_not_of(" \t\r\n"), b = typed.find_last_not_of(" \t\r\n");
  if (a == std::string::npos) return "";
  std::string s = typed.substr(a, b - a + 1);
  if (!s.compare(0, 9, "webcal://")) s = "https://" + s.substr(9);
  if (s.compare(0, 8, "https://") || s.size() < 12 || s.size() > 500) return "";
  for (const char c : s)
    if (static_cast<unsigned char>(c) <= ' ') return "";
  return s;
}

int64_t wallTime(time_t t) { return t + offsetAt(t, nullptr); }

const cal::Occurrence* firstEventOn(const Model& m, int daysAhead) {
  if (!m.now) return nullptr;
  const int64_t from = (wallTime(m.now) / cal::kDay + daysAhead) * cal::kDay;
  const cal::Occurrence* allDay = nullptr;
  for (const auto& e : m.events) {
    if (e.start >= from + cal::kDay) break;
    if (!e.allDay() && e.start >= from) return &e;
    if (e.allDay() && e.end > from && !allDay) allDay = &e;
  }
  return allDay;
}

const cal::Occurrence* nextEvent(const Model& m) {
  if (!m.now) return nullptr;
  const int64_t now = wallTime(m.now), today = now / cal::kDay * cal::kDay;
  const cal::Occurrence *allDay = nullptr, *longer = nullptr;
  for (const auto& e : m.events) {
    if (e.start >= today + cal::kDay) break;
    // One that began up to ten minutes ago still matters to somebody on the way out. After that, look ahead.
    if (!e.allDay() && e.start >= now - 600) return &e;
    if (e.allDay() && e.end > now) {
      if (e.start >= today && !allDay) allDay = &e;
      if (e.start < today && !longer) longer = &e;
    }
  }
  if (allDay) return allDay;
  // Something that has been going on for days is old news next to tomorrow's first event.
  const cal::Occurrence* tomorrow = firstEventOn(m, 1);
  return tomorrow ? tomorrow : longer;
}

std::string eventTime(const cal::Occurrence& e) {
  if (e.allDay()) return "All day";
  const int s = cal::secondOfDay(e.start);
  char b[8];
  snprintf(b, sizeof b, "%d:%02d", (s / 3600 + 11) % 12 + 1, s / 60 % 60);
  return b;
}

}  // namespace dash
