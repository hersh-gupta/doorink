// The phone page's answers, from the same code the reader runs. tools/page_server.py puts it behind a web address.
// Reads "path code length" and then the body, and writes "status length" and then the answer. The code is 4827.
#include <cstdio>
#include <iostream>
#include <iterator>
#include <fstream>
#ifdef _WIN32
#include <fcntl.h>
#include <io.h>
#endif

#include "../../lib/dash/phone.h"
#include "ask.h"
using namespace dash;

int main() {
#ifdef _WIN32
  _setmode(_fileno(stdin), _O_BINARY), _setmode(_fileno(stdout), _O_BINARY);
  _putenv("TZ=EST5EDT"), _tzset();
#endif
  // Never a real calendar: links with "good" in them get the made-up one, and others fail.
  const auto tryCalendar = [](const std::string& url) {
    if (url.find("good") == std::string::npos) return -1;
    std::ifstream f("test/fixtures/calendar.ics", std::ios::binary);
    const std::string ics{std::istreambuf_iterator<char>(f), {}};
    CalendarReader r(parseTime("2026-12-25T14:44:07-05:00"), 0);
    r.feed(ics.data(), ics.size());
    std::vector<cal::Occurrence> events;
    return r.finish(events) ? static_cast<int>(events.size()) : -1;
  };
  Settings s;
  s.calendars = {{"Home", "https://calendar.example.com/secret-one"}, {"Work", "https://calendar.example.com/secret-two"}};
  PhonePage::Reader can;
  can.tryCalendar = tryCalendar;
  can.tryLight = [](int percent, int warmth) { std::cerr << "LIGHT " << percent << "% warmth " << warmth << std::endl; };
  can.ask = ask;  // stops are really looked up
  auto open = std::make_unique<PhonePage>(s, "4827", can);
  std::string path, code;
  size_t length;
  while (std::cin >> path >> code >> length) {
    std::cin.get();
    std::string body(length, 0);
    std::cin.read(body.data(), length);
    if (code == "-") code.clear();
    PhonePage& page = *open;
    const PhonePage::Reply r = page.handle(path, code, body);
    std::cout << r.status << ' ' << r.json.size() << '\n' << r.json << std::flush;
    if (page.saved()) {
      std::cerr << "SAVED " << settingsJson(page.settings(), true) << std::endl;
      open = std::make_unique<PhonePage>(Settings(page.settings()), "4827", can);
    } else if (page.locked()) {
      std::cerr << "LOCKED" << std::endl;
      open = std::make_unique<PhonePage>(s, "4827", can);
    }
  }
}
