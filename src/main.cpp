// Doorink, an entryway dashboard: naps, wakes once a minute to move the clock and countdowns, and turns Wi-Fi on only
// for the few seconds an update takes.
#include <Arduino.h>
#include <BatteryMonitor.h>
#include <BoardConfig.h>
#include <FreeInkDisplay.h>
#include <FrontlightManager.h>
#include <Imu.h>
#include <InputManager.h>
#include <PowerManager.h>
#include <Preferences.h>
#include <Rtc.h>
#include <driver/gpio.h>
#include <driver/rtc_io.h>
#include <esp_heap_caps.h>
#include <esp_random.h>
#include <esp_sleep.h>
#include <esp_system.h>

#include <algorithm>
#include <atomic>
#include <esp_timer.h>
#include <sys/time.h>

#include "mbta.h"
#include "net.h"
#include "phone_server.h"
#include "setup_page.h"
#include "transit.h"
#include "util.h"

SET_LOOP_TASK_STACK_SIZE(16 * 1024);  // secure connections need more than the usual 8 KB

using namespace dash;

namespace {

constexpr auto kPower = static_cast<gpio_num_t>(BoardConfig::DEFAULT_DEVICE.input.power);
constexpr int kUp = BoardConfig::DEFAULT_DEVICE.input.up;
constexpr int kDown = BoardConfig::DEFAULT_DEVICE.input.down;
constexpr auto kSwitch = static_cast<gpio_num_t>(BoardConfig::DEFAULT_DEVICE.input.toggleSwitch);  // LOW is on
constexpr bool kHasSwitch = BoardConfig::DEFAULT_DEVICE.input.toggleSwitch >= 0;
constexpr bool kHasLight = BoardConfig::DEFAULT_DEVICE.frontlight.gpio >= 0 ||
                           BoardConfig::DEFAULT_DEVICE.i2cFrontlight.controller != BoardConfig::I2cFrontlightController::None;
// What any reader needs to run this. The canvas has a fixed size, and the buttons must be plain ones that connect to ground.
static_assert(BoardConfig::DEFAULT_DEVICE.displayWidth == Canvas::W && BoardConfig::DEFAULT_DEVICE.displayHeight == Canvas::H, "Needs an 800x480 screen");
static_assert(kPower >= 0 && kUp >= 0 && kDown >= 0 && !BoardConfig::DEFAULT_DEVICE.input.powerActiveHigh, "Needs power, up and down buttons");
constexpr uint32_t kAwakeAfterStartMs = 20000;  // time for a computer to reach it over USB before the first nap
constexpr uint64_t kLowBatteryCheckUs = 10ULL * 60 * 1000 * 1000;

freeink::FreeInkDisplay display(-1, -1, -1, -1, -1, -1);  // the pins come from the board profile
FrontlightManager light;
BatteryMonitor battery;
Rtc rtc;
Preferences store;
Model model;
std::string wifiName, wifiPassword;

time_t nextTransit = 0, nextWeather = 0, nextCalendars = 0, nextClockSync = 0, peekUntil = 0;
// The copy of each calendar that model.events came from.
struct Held {
  std::string version;
  int32_t day = -1;
} held[kMaxCalendars];
Asking asking[kMaxLines];
int transitFailures = 0, weatherFailures = 0, lowReadings = 0;
uint32_t startedMs = 0, lastPressMs = 0;
bool shownOnce = false;
Screen shown = Screen::Main;
int sinceClean = 0;

RTC_DATA_ATTR bool sleptOnLowBattery, sleptBySwitch;

// How long a charge lasts: when it was unplugged, and when each percent was first reached.
struct Run {
  uint32_t start = 0, latest = 0;
  uint8_t startPercent = 0, percent = 0;
  uint32_t reached[101] = {};
} run;
bool wasPlugged = false;

// The latest updates, kept through the naps, to see afterwards what happened while no computer was connected.
struct Tried {
  uint32_t at = 0;
  bool napped = false, transit = false, transitOk = false, weather = false, weatherOk = false;
  uint16_t joinMs = 0, allMs = 0, freeKb = 0;
  char problem[40] = "";
} tried[300];
uint32_t triedCount = 0, naps = 0, clockFixes = 0;
int worstClockFix = 0;
bool nappedSince = false;
// A restart wipes that list, so the latest restarts are also kept in the flash.
struct Start {
  uint32_t at;
  int32_t reason;  // esp_reset_reason()
} starts[8] = {};

// ---- Clock ----

void clockFromRtc() {
  Rtc::DateTime t;
  if (!rtc.now(t) || t.year < 2026 || t.year > 2099) return;
  char iso[32];
  snprintf(iso, sizeof iso, "%04u-%02u-%02uT%02u:%02u:%02uZ", t.year, t.month, t.day, t.hour, t.minute, t.second);
  const timeval tv = {parseTime(iso), 0};
  // The chip's own clock wanders while it naps; the RTC's crystal does not.
  const long long off = static_cast<long long>(tv.tv_sec) - time(nullptr);
  if (llabs(off) <= 1) return;
  settimeofday(&tv, nullptr);
  if (llabs(off) > 86400) return;  // it was not set at all
  clockFixes++;
  if (llabs(off) > abs(worstClockFix)) worstClockFix = off;
}

void rtcFromClock() {
  const time_t now = time(nullptr);
  struct tm t;
  gmtime_r(&now, &t);
  Rtc::DateTime d;
  d.year = t.tm_year + 1900, d.month = t.tm_mon + 1, d.day = t.tm_mday;
  d.hour = t.tm_hour, d.minute = t.tm_min, d.second = t.tm_sec, d.weekday = t.tm_wday;
  rtc.set(d);
}

time_t clockNow() {
  const time_t t = time(nullptr);
  return t > 1767225600 ? t : 0;  // before 2026: not set
}

// ---- Battery ----

void saveRun() { store.putBytes("run", &run, sizeof run); }

void readBattery() {
  bool known = false;
  const bool external = battery.isExternalPowerPresent(&known);
  model.plugged = (known && external) || Serial.isPlugged();
  uint16_t percent = 0;
  if (!battery.readPercentageChecked(percent)) return;
  // Single readings jump about by a few percent, so take a running average, starting afresh when the cable moves.
  static float average = -1;
  static bool averagePlugged = false;
  const bool firstReading = average < 0;
  if (firstReading || averagePlugged != model.plugged) average = percent;
  else average += (percent - average) / 4;
  averagePlugged = model.plugged;
  model.battery = std::min<int>(lroundf(average), 100);
  if (!model.now) return;
  if (!model.plugged) {
    // Just unplugged, or charged while this was not running: a new run.
    const bool begins = wasPlugged || !run.start || (firstReading && model.battery > run.percent + 10);
    if (begins) {
      run = Run{};
      run.start = model.now;
      run.startPercent = run.percent = model.battery;
    }
    const bool dropped = model.battery < run.percent;
    if (dropped) run.percent = model.battery;
    if (!run.reached[run.percent]) run.reached[run.percent] = model.now;
    run.latest = model.now;
    model.battery = run.percent;  // never shown going up while unplugged
    if (begins || dropped) saveRun();
  } else if (!wasPlugged && run.start) {
    saveRun();
  }
  wasPlugged = model.plugged;
}

void printRun() {
  if (!run.start) return;
  Serial.printf("[battery] run from %u%%\n", run.startPercent);
  for (int p = 100; p >= 0; p--)
    if (run.reached[p]) Serial.printf("[battery] %d%% after %lu min\n", p, static_cast<unsigned long>((run.reached[p] - run.start) / 60));
}

void noteStart() {
  if (store.getBytesLength("starts") == sizeof starts) store.getBytes("starts", starts, sizeof starts);
  std::rotate(std::begin(starts), std::end(starts) - 1, std::end(starts));
  starts[0] = {static_cast<uint32_t>(clockNow()), static_cast<int32_t>(esp_reset_reason())};
  store.putBytes("starts", starts, sizeof starts);
}

void printRecord() {
  Serial.setTxTimeoutMs(200);  // here the computer is listening, so wait for it
  printRun();
  const auto when = [](time_t at) {
    char text[20];
    struct tm w;
    localtime_r(&at, &w);
    strftime(text, sizeof text, "%m-%d %H:%M:%S", &w);
    return std::string(text);
  };
  for (const Start& s : starts)
    if (s.reason) Serial.printf("[start] %s reason %ld\n", when(s.at).c_str(), static_cast<long>(s.reason));
  constexpr uint32_t kept = std::size(tried);
  Serial.printf("[tried] now %s, up %lu min, %lu naps, clock put right %lu times, by %d s at most. Showing %lu of %lu updates\n",
                when(clockNow()).c_str(), static_cast<unsigned long>(millis() / 60000), static_cast<unsigned long>(naps),
                static_cast<unsigned long>(clockFixes), worstClockFix, static_cast<unsigned long>(std::min(triedCount, kept)),
                static_cast<unsigned long>(triedCount));
  for (uint32_t i = triedCount > kept ? triedCount - kept : 0; i < triedCount; i++) {
    const Tried& t = tried[i % kept];
    Serial.printf("[tried] %s %s transit %s weather %s join %u ms, all %u ms, %u KB free %s\n", when(t.at).c_str(), t.napped ? "nap  " : "awake",
                  !t.transit ? "-   " : t.transitOk ? "ok  " : "FAIL", !t.weather ? "-   " : t.weatherOk ? "ok  " : "FAIL", t.joinMs, t.allMs,
                  t.freeKb, t.problem);
  }
  Serial.println("[tried] end");
  Serial.setTxTimeoutMs(1);
}

void answerComputer() {
  if (Serial.available() && Serial.read() == '?') printRecord();
}

// ---- Screen ----

void present(bool clean, bool inverted = false) {
  Canvas c(display.getFrameBuffer());
  if (kUpsideDown) c.rotate180();
  display.setInverted(inverted);
  display.displayBuffer(clean ? freeink::FreeInkDisplay::HALF_REFRESH : freeink::FreeInkDisplay::FAST_REFRESH);
  // A small refresh leaves the panel's high-voltage supply on. It would drain the battery all through the nap.
  display.powerOffBetweenFrames();
}

void shine(int percent, int warmth) {
  if (percent) {
    light.setColorTemperature(warmth);
    light.setBrightness(percent);
  } else {
    light.off();
  }
}

int lit = -1;  // what the light was last set to, or -1 when it may be anything

bool nightLit = false;
LightButton lightButton;

void applyLight() {
  const int percent = lightPercent(nightLit, lightButton), want = percent ? percent * 1000 + settings.nightWarmth : 0;
  if (lit == want) return;
  lit = want;
  shine(percent, settings.nightWarmth);
}

void setLight(bool night) {
  nightLit = night;
  applyLight();
}

bool downHeld = false;

// Call often while waiting: Down turns the light on or off, and a minute turns it off. Where Down means something
// else, only the minute counts.
void watchLight(bool button = true) {
  static uint32_t changed = 0;
  const uint32_t now = millis();
  const bool down = digitalRead(kDown) == LOW;
  if (down != downHeld && now - changed > 50) {  // anything quicker is the button's own bounce
    downHeld = down, changed = now;
    if (down && button) lightButton.press(now);
  }
  lightButton.expire(now);
  applyLight();
}

void showDashboard(bool forceClean = false) {
  Screen s = screenFor(model);
  setLight(s == Screen::Night);
  if (s == Screen::Night && model.now < peekUntil) s = troubleLine(model) >= 0 ? Screen::Trouble : Screen::Main;
  Canvas c(display.getFrameBuffer());
  if (s == Screen::Main) drawMain(c, model);
  else if (s == Screen::Trouble) drawTrouble(c, model);
  else drawNight(c, model);
  // A flash now and then clears the faint leftovers of old numbers.
  const bool clean = forceClean || !shownOnce || s != shown || ++sinceClean >= 30;
  if (clean) sinceClean = 0;
  present(clean, s == Screen::Night);
  shown = s;
  shownOnce = true;
}

template <typename Draw>
void showPage(Draw draw) {
  Canvas c(display.getFrameBuffer());
  draw(c);
  present(true);
}

// ---- Updates ----

// Departures and alerts for one stop, from Transitous.
bool askTransitous(int i) {
  const LineConfig& l = settings.lines[i];
  bool got = false;
  // At a big station the first answer may hold too few of this line's departures. What works is remembered.
  for (int attempt = 0; attempt < 3; attempt++) {
    DepartureReader reader(l, i, clockNow());
    Departures d;
    Notes notes;
    const bool ok = net::get(departuresUrl(l, asking[i]), [&](const char* data, size_t n) { reader.feed(data, n); }, kTransitAgent) &&
                    reader.finish(d, notes);
    if (!ok) break;
    got = true;
    model.now = clockNow();
    d.fetched = model.now;
    d.seenLive = model.lines[i].seenLive || !d.times.empty();
    model.lines[i] = d;
    mergeAlerts(model.alerts, i, notes.now);
    mergeAlerts(model.planned, i, settings.alertPlanned ? notes.planned : std::vector<Alert>{});
    mergeAlerts(model.access, i, settings.alertAccess ? notes.access : std::vector<Alert>{});
    model.alertsFetched = model.noticesFetched = model.now;
    if (!reader.askAgain(asking[i])) break;
  }
  return got;
}

#if DOORINK_MBTA
bool askMbta(int i) {
  std::string body;
  Departures d, before = model.lines[i];
  if (!net::get(predictionsUrl(settings.lines[i]), body) || !parsePredictions(body, d)) return false;
  model.now = clockNow();
  d.fetched = model.now;
  d.seenLive = before.seenLive || !d.times.empty();
  if (!before.timetableFetched) before.timetable.clear();  // that one was from Transitous, which names trips differently
  carryOver(d, before, model.now);
  model.lines[i] = d;
  if (!fillsGaps(settings.lines[i]) && !minutesToGo(model, i).empty()) return true;
  // The timetable holds for hours, so one answer serves for the next one.
  if (d.timetableFetched && model.now - d.timetableFetched < 3600) return true;
  if (net::get(schedulesUrl(settings.lines[i], model.now), body) && parseSchedules(body, d)) {
    d.timetableFetched = model.now;
    model.lines[i] = d;
  }
  return true;
}

// The alerts now in force, for the lines in `which`, a bit for each.
void askMbtaAlerts(int which) {
  std::string body;
  std::vector<Alert> all;
  if (!net::get(alertsUrl(), body) || !parseAlerts(body, clockNow(), all)) return;
  for (size_t i = 0; i < settings.lines.size(); i++) {
    if (!(which & 1 << i)) continue;
    std::vector<Alert> mine;
    for (Alert a : all)
      if (a.lines & 1 << i) a.lines = 1 << i, a.stops &= 1 << i, mine.push_back(a);
    mergeAlerts(model.alerts, i, mine);
  }
  model.alertsFetched = clockNow();
}
#endif

bool updateTransit() {
  bool shownRead = false;
  int backup = 0;
  for (int i = 0; i < static_cast<int>(settings.lines.size()); i++) {
    // The third stop is on the screen only in times of trouble. Otherwise it is asked about just for its alerts.
    if (i >= 2 && !settings.lines[i].alerts && troubleLine(model) < 0) continue;
    bool ok = askTransitous(i);
#if DOORINK_MBTA
    const Departures& d = model.lines[i];
    if (fromMbta(settings.lines[i]) && (!ok || (d.times.empty() && d.timetable.empty())) && askMbta(i)) ok = true, backup |= 1 << i;
#endif
    if (ok && i < 2) shownRead = true;
    // Alerts that could not be read again for a while may be long over.
    if (!ok && clockNow() - model.lines[i].fetched > 25 * 60) mergeAlerts(model.alerts, i, {});
  }
#if DOORINK_MBTA
  if (backup) askMbtaAlerts(backup);
#endif
  if (backup) Serial.printf("[transit] asked the MBTA itself for %d\n", backup);
  net::closeConnection();
  return shownRead;
}

bool updateWeather() {
  std::string body;
  const bool ok = net::get(weatherUrl(), body) && parseWeather(body, model.weather);
  if (ok) model.weather.fetched = clockNow();
  net::closeConnection();
  return ok;
}

// Calendars change rarely, so most checks stop at the first few bytes. A new day needs a full read even then: only
// the next two weeks are kept, and that moves along.
bool updateCalendars() {
  const uint32_t t0 = millis();
  const int32_t today = wallTime(model.now) / 86400;
  bool ok = true;
  for (size_t i = 0; i < model.calendars.size(); i++) {
    if (millis() - t0 > 45000) return false;
    const Calendar& c = model.calendars[i];
    std::string version = held[i].day == today ? held[i].version : "";
    CalendarReader reader(model.now, i);
    const net::Fetched f = net::stream(c.url, version, [&](const char* data, size_t n) { reader.feed(data, n); });
    if (f == net::Fetched::Unchanged) continue;
    const bool read = f == net::Fetched::Read && reader.finish(model.events);
    if (read) held[i] = {version, today};
    Serial.printf("[calendar] %u: %s\n", static_cast<unsigned>(i + 1), read ? reader.report().c_str() : "not read");
    ok = ok && read;
  }
  return ok;
}

void update(bool everything) {
  model.now = clockNow();
  const time_t tick = time(nullptr);  // counts from 0 until the clock is set, which is enough to space out retries
  const bool transit = everything || (!isNight(model.now) && tick >= nextTransit);
  const bool weather = everything || tick >= nextWeather;
  if (wifiName.empty() || (!transit && !weather)) return;
  // Calendars never turn Wi-Fi on by themselves; they go along with the others.
  const bool calendars = !model.calendars.empty() && (everything || tick >= nextCalendars);

  // If anything in the network code ever hangs, start again rather than show a frozen clock.
  static esp_timer_handle_t guard = nullptr;
  if (!guard) {
    const esp_timer_create_args_t a = {.callback = [](void*) { esp_restart(); }, .arg = nullptr,
                                       .dispatch_method = ESP_TIMER_TASK, .name = "guard", .skip_unhandled_events = false};
    esp_timer_create(&a, &guard);
  }
  if (guard) esp_timer_start_once(guard, 240ULL * 1000 * 1000);

  setCpuFrequencyMhz(240);
  const uint32_t t0 = millis();
  Tried t;
  t.napped = nappedSince, nappedSince = false;
  t.transit = transit, t.weather = weather;
  t.freeKb = heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL) / 1024;
  bool ok = net::join(wifiName, wifiPassword);
  t.joinMs = std::min<uint32_t>(millis() - t0, 65535);
  if (ok && (!model.now || tick >= nextClockSync)) {
    if (net::syncClock()) {
      rtcFromClock();
      nextClockSync = clockNow() + 24 * 3600;
    }
  }
  model.now = clockNow();
  ok = ok && model.now;
  // Counted from when this began, or a slow connection would make every interval a minute longer. Each keeps its own
  // time, so that trouble with the weather does not hold back the trains.
  const time_t began = tick > 1767225600 ? tick : time(nullptr);
  const auto next = [&](int& failures, bool good, int usual) {
    failures = good ? 0 : std::min(failures + 1, 5);
    return began + (good ? usual : retryMinutes(failures, usual)) * 60 - 20;
  };
  if (transit) {
    t.transitOk = ok && updateTransit();
    nextTransit = next(transitFailures, t.transitOk, transitInterval(began));
  }
  if (weather) {
    t.weatherOk = ok && updateWeather();
    nextWeather = next(weatherFailures, t.weatherOk, isNight(began) ? kNightMinutes : settings.weatherMinutes);
  }
  ok = (!transit || t.transitOk) && (!weather || t.weatherOk);
  if (model.now && calendars && net::joined()) {
    // After a button press somebody is standing there: show the trains before asking about calendars.
    if (everything && shownOnce) showDashboard();
    // A broken link must not hold back the trains, so this does not count towards `ok`.
    const bool read = updateCalendars();
    if (read) model.calendarsFetched = clockNow();
    nextCalendars = began + (read ? settings.calendarMinutes : 30) * 60 - 20;
  }
  net::off();
  setCpuFrequencyMhz(80);
  if (guard) esp_timer_stop(guard);

  t.at = began;
  t.allMs = std::min<uint32_t>(millis() - t0, 65535);
  snprintf(t.problem, sizeof t.problem, "%s", net::problem().c_str());
  tried[triedCount++ % std::size(tried)] = t;
  Serial.printf("[update] %s in %lu ms %s\n", ok ? "done" : "failed", static_cast<unsigned long>(millis() - t0), t.problem);
  model.now = clockNow();
}

// ---- Waiting and buttons ----

bool pressed() { return digitalRead(kPower) == LOW; }

// Whether the side switch says to be off. A moment's contact as it slides does not count.
bool switchedOff() {
  if (!kHasSwitch || !settings.switchOff) return false;
  for (int i = 0; i < 5; i++, delay(10))
    if (digitalRead(kSwitch) == HIGH) return false;
  return true;
}

enum class Wake { Minute, Power, Up, Off };

// Until just past the next minute, or a button press. Down only changes the light, so the wait goes on.
Wake waitForMinute() {
  const time_t now = time(nullptr);
  const uint32_t start = millis(), total = (60 - now % 60) * 1000 + 200;
  while (millis() - start < total) {
    watchLight();
    if (pressed()) return Wake::Power;
    if (digitalRead(kUp) == LOW) return Wake::Up;
    if (switchedOff()) return Wake::Off;
    const uint32_t gone = millis() - start;
    if (gone >= total) break;
    const uint32_t left = lightButton.nap(millis(), total - gone);
    // Napping cuts the USB connection, which is the way back in for new firmware. So: never while plugged in, nor
    // soon after starting or a button press.
    if (downHeld || model.plugged || millis() - startedMs < kAwakeAfterStartMs || millis() - lastPressMs < kAwakeAfterStartMs) {
      answerComputer();
      delay(20);
      continue;
    }
    Serial.flush();
    naps++, nappedSince = true;
    esp_sleep_enable_timer_wakeup(left * 1000ULL);
    std::vector<gpio_num_t> buttons = {kPower, static_cast<gpio_num_t>(kUp), static_cast<gpio_num_t>(kDown)};
    if (kHasSwitch && settings.switchOff) buttons.push_back(kSwitch);
    for (const auto pin : buttons) gpio_wakeup_enable(pin, GPIO_INTR_LOW_LEVEL);
    esp_sleep_enable_gpio_wakeup();
    esp_light_sleep_start();
    for (const auto pin : buttons) {
      gpio_wakeup_disable(pin);
      gpio_set_intr_type(pin, GPIO_INTR_DISABLE);  // or a held button would interrupt without end
    }
    esp_sleep_disable_wakeup_source(ESP_SLEEP_WAKEUP_ALL);
  }
  return Wake::Minute;
}

void loadWifi() {
  wifiName = store.getString("wifi", "").c_str();
  wifiPassword = store.getString("password", "").c_str();
  model.hasWifi = !wifiName.empty();
}

// Starts over with these settings: what was fetched for the old stops and calendars means nothing now.
void useSettings(const Settings& s) {
  if (!(s.place == settings.place) || s.fahrenheit != settings.fahrenheit) model.weather = Weather{};
  settings = s;
  setenv("TZ", clockRule(settings.place.zone), 1);  // reading the settings made sure that there is one
  tzset();
  for (Departures& d : model.lines) d = Departures{};
  for (Asking& a : asking) a = Asking{};
  model.alerts.clear(), model.planned.clear(), model.access.clear(), model.events.clear();
  model.alertsFetched = model.noticesFetched = model.calendarsFetched = 0;
  model.calendars = settings.shownCalendars();
  for (Held& h : held) h = Held{};
  nextTransit = nextWeather = nextCalendars = 0;
}

void loadSettings() {
  Settings s;
  const size_t size = store.getBytesLength("settings");
  if (size && size < 16 * 1024) {
    std::string json(size, 0), problem;
    store.getBytes("settings", json.data(), size);
    if (!readSettings(json, s, problem)) Serial.printf("[settings] using the first ones: %s\n", problem.c_str());
  }
  useSettings(s);
}

int tryCalendar(const std::string& url) {
  std::vector<cal::Occurrence> events;
  std::string version;
  CalendarReader reader(clockNow(), 0);
  const bool ok = net::stream(url, version, [&](const char* data, size_t n) { reader.feed(data, n); }) == net::Fetched::Read &&
                  reader.finish(events);
  return ok ? static_cast<int>(events.size()) : -1;
}

// The phone page runs only from here to the end of this function, and Wi-Fi is off again after it.
void openPhonePage() {
  setCpuFrequencyMhz(240);
  showPage([&](Canvas& c) { drawMessage(c, "Phone page", "Joining the Wi-Fi"); });
  if (!net::join(wifiName, wifiPassword) || (!clockNow() && !net::syncClock())) {
    net::off();
    showPage([&](Canvas& c) { drawMessage(c, "Phone page", "The Wi-Fi did not connect"); });
    delay(4000);
  } else {
    char code[5];
    snprintf(code, sizeof code, "%04lu", static_cast<unsigned long>(esp_random() % 10000));
    std::atomic<bool> tried{false};
    PhonePage::Reader can;
    can.tryCalendar = tryCalendar;
    if (kHasLight) can.tryLight = [&](int percent, int warmth) { tried = true, shine(percent, warmth); };
    can.ask = [](const std::string& url, const net::Piece& piece) { return net::get(url, piece, kTransitAgent); };
    can.hasSwitch = kHasSwitch;
    PhonePage page(settings, code, can);
    showPage([&](Canvas& c) { drawPhone(c, net::address(), code); });
    while (pressed() || digitalRead(kUp) == LOW) delay(20);
    delay(50);
    Serial.println("[phone] open");
    const bool served = servePhonePage(page, [&] {
      if (!tried) watchLight();  // once the page shows a light, that one stays until the page closes
      return pressed() || switchedOff();
    });
    net::off();
    if (!served) {
      showPage([&](Canvas& c) { drawMessage(c, "Phone page", "It could not start. Try again."); });
      delay(4000);
    }
    if (page.saved()) {
      const std::string json = settingsJson(page.settings(), true);
      const bool kept = store.putBytes("settings", json.data(), json.size()) == json.size();
      useSettings(page.settings());
      showPage([&](Canvas& c) { drawMessage(c, kept ? "Saved" : "Could not save", kept ? "Updating now" : "These last until it restarts"); });
      if (!kept) delay(4000);
    }
    if (tried) {
      lightButton.on = false;
      lit = -1;
    }
    setLight(isNight(clockNow()));
    Serial.printf("[phone] closed, %s\n", page.saved() ? "saved" : page.locked() ? "too many wrong codes" : "nothing changed");
  }
  while (pressed()) delay(20);
  setCpuFrequencyMhz(80);
}

void setUpWifi() {
  std::string message = "Set up Wi-Fi";
  char code[9];
  snprintf(code, sizeof code, "%08lu", static_cast<unsigned long>(esp_random() % 100000000));
  lightButton.on = false;
  setLight(false);
  setCpuFrequencyMhz(240);
  for (;;) {
    showPage([&](Canvas& c) { drawSetup(c, "Doorink-Setup", code, message); });
    while (pressed()) delay(20);
    std::string name, password;
    if (!askForWifi("Doorink-Setup", code, pressed, name, password)) break;
    showPage([&](Canvas& c) { drawMessage(c, "Connecting", name); });
    const bool ok = net::join(name, password);
    net::off();
    if (ok) {
      store.putString("wifi", name.c_str());
      store.putString("password", password.c_str());
      loadWifi();
      nextClockSync = 0;
      break;
    }
    message = "That didn't connect";
  }
  while (pressed()) delay(20);
  setCpuFrequencyMhz(80);
}

void showStatus() {
  Status s;
  s.battery = model.battery;
  s.plugged = model.plugged;
  if (run.start) {
    s.startPercent = run.startPercent;
    s.unpluggedMinutes = (run.latest - run.start) / 60;
  }
  s.wifi = wifiName;
  const time_t last = std::max(model.alertsFetched, model.weather.fetched);
  s.updated = last ? clockText(last) : "Not yet";
  showPage([&](Canvas& c) { drawStatus(c, s); });
  while (pressed() || digitalRead(kUp) == LOW) delay(20);
  delay(50);  // the button's own bounce
  for (const uint32_t t0 = millis(); millis() - t0 < 20000; delay(20)) {
    watchLight(false);
    if (pressed() || switchedOff()) break;
    if (digitalRead(kUp) == LOW) return wifiName.empty() ? setUpWifi() : openPhonePage();
    if (digitalRead(kDown) == LOW) return setUpWifi();
  }
  while (pressed()) delay(20);
}

// A short press updates now, and shows the main screen even at night. Holding it shows the status page.
void onPress() {
  const uint32_t t0 = millis();
  lastPressMs = t0;
  while (pressed() && millis() - t0 < 800) delay(10);
  if (pressed()) {
    showStatus();
    update(!model.now || !model.alertsFetched);  // a network or settings that were just changed
  } else {
    model.now = clockNow();
    peekUntil = model.now + 60;
    update(true);
  }
  lastPressMs = millis();
  showDashboard(true);
}

// Up shows the calendar for a minute, or until the next press. With the calendar off, it shows the status page.
void onUp() {
  lastPressMs = millis();
  if (!settings.calendarOn) {
    showStatus();
    update(!model.now || !model.alertsFetched);
    lastPressMs = millis();
    return showDashboard(true);
  }
  model.now = clockNow();
  showPage([](Canvas& c) { drawCalendar(c, model); });
  while (digitalRead(kUp) == LOW) delay(20);
  delay(50);  // the button's own bounce
  for (const uint32_t t0 = millis(); millis() - t0 < 60000 && !pressed() && digitalRead(kUp) == HIGH && !switchedOff(); delay(20)) watchLight();
  while (pressed() || digitalRead(kUp) == LOW) delay(20);
  lastPressMs = millis();
  model.now = clockNow();
  showDashboard(true);
}

// ---- Off: an empty battery, or the side switch ----

void holdPowerForSleep() {
  light.off();
  for (const int pin : {BoardConfig::ACTIVE.power.latch0, BoardConfig::ACTIVE.power.latch1}) {
    if (pin < 0) continue;
    const auto latch = static_cast<gpio_num_t>(pin);  // keeps the board powered
    gpio_hold_dis(latch);
    pinMode(latch, OUTPUT);
    digitalWrite(latch, HIGH);
    gpio_hold_en(latch);
  }
  freeink::PowerManager::powerDownRailsForSleep();
}

[[noreturn]] void deepSleepUntilCharged() {
  sleptOnLowBattery = true;
  holdPowerForSleep();
  esp_sleep_enable_timer_wakeup(kLowBatteryCheckUs);
  freeink::PowerManager::deepSleepUntilPowerButton();
}

// The deepest sleep there is, with no clock running. Sliding the switch back starts it afresh. So does the power
// button, but with the switch still on that only matters while plugged in.
[[noreturn]] void deepSleepUntilSwitched() {
  sleptBySwitch = true;
  holdPowerForSleep();
  esp_sleep_enable_ext0_wakeup(kSwitch, HIGH);
  rtc_gpio_pulldown_dis(kSwitch);
  rtc_gpio_pullup_en(kSwitch);
  freeink::PowerManager::deepSleepUntilPowerButton();
}

// Returns when the switch is slid back. On battery it sleeps instead, and never returns.
void turnedOff(bool pictureIsThere) {
  lightButton.on = false;
  setLight(false);
  if (!pictureIsThere) showPage([](Canvas& c) { c.picture(); });
  Serial.println("[switch] off");
  for (uint32_t checked = millis(); switchedOff(); delay(50)) {
    // While plugged in it only waits, so that a computer can still reach it.
    if (millis() - checked > 5000) checked = millis(), model.now = clockNow(), readBattery();
    if (!model.plugged && millis() - startedMs > kAwakeAfterStartMs) {
      saveRun();
      display.deepSleep();
      deepSleepUntilSwitched();
    }
    answerComputer();
  }
  Serial.println("[switch] on");
  lastPressMs = millis();
  clockFromRtc();
  model.now = clockNow();
  shownOnce = false;
  showDashboard(true);
  update(false);
  showDashboard();
}

}  // namespace

void setup() {
  BoardConfig::holdPowerRails();  // first: it keeps the board on
  startedMs = millis();
  pinMode(kPower, INPUT_PULLUP);
  pinMode(kUp, INPUT_PULLUP);
  pinMode(kDown, INPUT_PULLUP);
  if (kHasSwitch) pinMode(kSwitch, INPUT_PULLUP);
  Serial.begin(115200);
  Serial.setTxTimeoutMs(1);  // never wait for a computer that is not listening
  BatteryMonitor::configureCharger();  // the stock charging settings, as CrossFade sets them

  rtc.begin();
  clockFromRtc();
  store.begin("piccodash");  // from before it was called Doorink; a new name would lose everybody's settings
  if (store.getBytesLength("run") == sizeof run) store.getBytes("run", &run, sizeof run);
  noteStart();
  loadWifi();
  loadSettings();
  model.now = clockNow();
  readBattery();

  // Only the ten-minute check may go straight back to sleep. The power button, a reset or new firmware always starts
  // it fully, so a computer can reach it.
  if (sleptOnLowBattery && esp_sleep_get_wakeup_cause() == ESP_SLEEP_WAKEUP_TIMER && !model.plugged &&
      model.battery <= kLowBatteryPercent + 3)
    deepSleepUntilCharged();  // still empty: the screen already says so
  sleptOnLowBattery = false;
  const bool pictureIsThere = sleptBySwitch && switchedOff();
  sleptBySwitch = false;
  if (pictureIsThere && !model.plugged) deepSleepUntilSwitched();  // the power button alone does not turn it on

  // Nothing uses touch or the motion sensor yet, so put both to sleep.
  static InputManager input;
  input.begin();
  const bool touchAsleep = input.prepareForDeepSleep();
  Imu imu;
  const bool imuAsleep = imu.begin() && imu.sleep();
  light.begin();
  setLight(false);
  display.begin();
  Serial.printf("[start] battery %d%%, %s, Wi-Fi %s\n", model.battery, model.plugged ? "plugged in" : "on battery",
                wifiName.empty() ? "not set up" : "set up");
  Serial.printf("[start] touch %s, motion sensor %s\n", touchAsleep ? "asleep" : "STILL ON", imuAsleep ? "asleep" : "STILL ON");
  printRun();

  setCpuFrequencyMhz(80);
  if (switchedOff()) {
    turnedOff(pictureIsThere);
    if (!wifiName.empty()) return;  // it has just updated
  }
  if (wifiName.empty()) setUpWifi();
  else showDashboard();
  update(true);
  showDashboard();
}

void loop() {
  switch (waitForMinute()) {
    case Wake::Power: return onPress();
    case Wake::Up: return onUp();
    case Wake::Off: return turnedOff(false);
    case Wake::Minute: break;
  }
  clockFromRtc();
  model.now = clockNow();
  readBattery();
  if (!model.plugged && model.battery >= 0 && model.battery <= kLowBatteryPercent) {
    if (++lowReadings >= 3 && millis() - lastPressMs > kAwakeAfterStartMs) {
      saveRun();
      showPage([](Canvas& c) { drawMessage(c, "Battery empty", "Plug me in to carry on"); });
      display.deepSleep();
      deepSleepUntilCharged();
    }
  } else {
    lowReadings = 0;
  }
  update(false);
  showDashboard();
}
