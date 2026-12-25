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
#include <esp_random.h>
#include <esp_sleep.h>

#include <atomic>
#include <esp_timer.h>
#include <sys/time.h>

#include "dash.h"
#include "net.h"
#include "phone_server.h"
#include "setup_page.h"

SET_LOOP_TASK_STACK_SIZE(16 * 1024);  // secure connections need more than the usual 8 KB

using namespace dash;

namespace {

constexpr auto kPower = static_cast<gpio_num_t>(BoardConfig::DEFAULT_DEVICE.input.power);
constexpr int kUp = BoardConfig::DEFAULT_DEVICE.input.up;
constexpr int kDown = BoardConfig::DEFAULT_DEVICE.input.down;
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
int failures = 0, lowReadings = 0;
uint32_t startedMs = 0, lastPressMs = 0;
bool shownOnce = false;
Screen shown = Screen::Main;
int sinceClean = 0;

RTC_DATA_ATTR bool sleptOnLowBattery;

// How long a charge lasts: when it was unplugged, and when each percent was first reached.
struct Run {
  uint32_t start = 0, latest = 0;
  uint8_t startPercent = 0, percent = 0;
  uint32_t reached[101] = {};
} run;
bool wasPlugged = false;

// ---- Clock ----

void clockFromRtc() {
  Rtc::DateTime t;
  if (!rtc.now(t) || t.year < 2026 || t.year > 2099) return;
  char iso[32];
  snprintf(iso, sizeof iso, "%04u-%02u-%02uT%02u:%02u:%02uZ", t.year, t.month, t.day, t.hour, t.minute, t.second);
  const timeval tv = {parseTime(iso), 0};
  // The chip's own clock wanders while it naps; the RTC's crystal does not.
  if (llabs(static_cast<long long>(tv.tv_sec) - time(nullptr)) > 1) settimeofday(&tv, nullptr);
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

void updateLine(int i) {
  std::string body;
  Departures d;
  if (!net::get(predictionsUrl(settings.lines[i]), body) || !parsePredictions(body, d)) return;
  model.now = clockNow();
  d.fetched = model.now;
  model.lines[i] = d;
  if (!minutesToGo(model, i).empty()) return;
  // No live trains that can be reached: fall back to the timetable, without the trips marked as canceled.
  if (net::get(schedulesUrl(settings.lines[i], model.now), body) && parseSchedules(body, d)) model.lines[i] = d;
}

// Planned work and elevators change slowly, so they are asked for along with the weather.
void updateNotices() {
  std::string body;
  bool ok = true;
  model.planned.clear();
  model.access.clear();
  if (settings.alertPlanned) ok = net::get(plannedUrl(), body) && parseAlerts(body, clockNow(), model.planned, 7);
  if (settings.alertAccess) ok = net::get(accessUrl(), body) && parseAlerts(body, clockNow(), model.access) && ok;
  model.noticesFetched = clockNow();
  if (!ok) Serial.println("[notices] not all read");
}

bool updateTransit(bool notices) {
  std::string body;
  if (net::get(alertsUrl(), body) && parseAlerts(body, clockNow(), model.alerts)) model.alertsFetched = clockNow();
  const time_t before = model.lines[0].fetched, before66 = model.lines[1].fetched;
  updateLine(0);
  updateLine(1);
  if (troubleLine(model) >= 0 && settings.lines.size() > 2) updateLine(2);
  if (notices) updateNotices();
  net::closeConnection();
  return model.lines[0].fetched != before || model.lines[1].fetched != before66;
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
  bool ok = net::join(wifiName, wifiPassword);
  if (ok && (!model.now || tick >= nextClockSync)) {
    if (net::syncClock()) {
      rtcFromClock();
      nextClockSync = clockNow() + 24 * 3600;
    }
  }
  model.now = clockNow();
  ok = ok && model.now;
  if (ok && transit) {
    ok = updateTransit(weather);
    if (ok) nextTransit = model.now + transitInterval(model.now) * 60 - 20;
  }
  if (ok && weather) {
    ok = updateWeather();
    if (ok) nextWeather = model.now + (isNight(model.now) ? kNightMinutes : settings.weatherMinutes) * 60 - 20;
  }
  if (model.now && calendars && net::joined()) {
    // After a button press somebody is standing there: show the trains before asking about calendars.
    if (everything && shownOnce) showDashboard();
    // A broken link must not hold back the trains, so this does not count towards `ok`.
    const bool read = updateCalendars();
    if (read) model.calendarsFetched = clockNow();
    nextCalendars = model.now + (read ? settings.calendarMinutes : 30) * 60 - 20;
  }
  net::off();
  setCpuFrequencyMhz(80);
  if (guard) esp_timer_stop(guard);

  failures = ok ? 0 : std::min(failures + 1, 5);
  if (!ok) {  // try again after 1, 2, 4, 8, then 16 minutes
    const time_t again = time(nullptr) + (60 << (failures - 1)) - 20;
    if (transit) nextTransit = std::max(nextTransit, again);
    if (weather) nextWeather = std::max(nextWeather, again);
  }
  Serial.printf("[update] %s in %lu ms\n", ok ? "done" : "failed", static_cast<unsigned long>(millis() - t0));
  model.now = clockNow();
}

// ---- Waiting and buttons ----

bool pressed() { return digitalRead(kPower) == LOW; }

enum class Wake { Minute, Power, Up };

// Until just past the next minute, or a button press. Down only changes the light, so the wait goes on.
Wake waitForMinute() {
  const time_t now = time(nullptr);
  const uint32_t start = millis(), total = (60 - now % 60) * 1000 + 200;
  while (millis() - start < total) {
    watchLight();
    if (pressed()) return Wake::Power;
    if (digitalRead(kUp) == LOW) return Wake::Up;
    const uint32_t gone = millis() - start;
    if (gone >= total) break;
    const uint32_t left = lightButton.nap(millis(), total - gone);
    // Napping cuts the USB connection, which is the way back in for new firmware. So: never while plugged in, nor
    // soon after starting or a button press.
    if (downHeld || model.plugged || millis() - startedMs < kAwakeAfterStartMs || millis() - lastPressMs < kAwakeAfterStartMs) {
      delay(20);
      continue;
    }
    Serial.flush();
    esp_sleep_enable_timer_wakeup(left * 1000ULL);
    constexpr gpio_num_t buttons[] = {kPower, static_cast<gpio_num_t>(kUp), static_cast<gpio_num_t>(kDown)};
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
  settings = s;
  for (Departures& d : model.lines) d = Departures{};
  model.alerts.clear(), model.planned.clear(), model.access.clear(), model.events.clear();
  model.alertsFetched = model.noticesFetched = model.calendarsFetched = 0;
  model.calendars = settings.calendars;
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
    PhonePage page(settings, code, tryCalendar, [&](int percent, int warmth) { tried = true, shine(percent, warmth); });
    showPage([&](Canvas& c) { drawPhone(c, net::address(), code); });
    while (pressed() || digitalRead(kUp) == LOW) delay(20);
    delay(50);
    Serial.println("[phone] open");
    const bool served = servePhonePage(page, [&] {
      if (!tried) watchLight();  // once the page shows a light, that one stays until the page closes
      return pressed();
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
  while (pressed()) delay(20);
  for (const uint32_t t0 = millis(); millis() - t0 < 20000; delay(20)) {
    watchLight(false);
    if (pressed()) break;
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

// Up shows the calendar for a minute, or until the next press.
void onUp() {
  lastPressMs = millis();
  model.now = clockNow();
  showPage([](Canvas& c) { drawCalendar(c, model); });
  while (digitalRead(kUp) == LOW) delay(20);
  delay(50);  // the button's own bounce
  for (const uint32_t t0 = millis(); millis() - t0 < 60000 && !pressed() && digitalRead(kUp) == HIGH; delay(20)) watchLight();
  while (pressed() || digitalRead(kUp) == LOW) delay(20);
  lastPressMs = millis();
  model.now = clockNow();
  showDashboard(true);
}

// ---- Empty battery ----

[[noreturn]] void deepSleepUntilCharged() {
  sleptOnLowBattery = true;
  light.off();
  const auto latch = static_cast<gpio_num_t>(BoardConfig::ACTIVE.power.latch0);  // keeps the board powered
  gpio_hold_dis(latch);
  pinMode(latch, OUTPUT);
  digitalWrite(latch, HIGH);
  gpio_hold_en(latch);
  freeink::PowerManager::powerDownRailsForSleep();
  esp_sleep_enable_timer_wakeup(kLowBatteryCheckUs);
  freeink::PowerManager::deepSleepUntilPowerButton();
}

}  // namespace

void setup() {
  BoardConfig::holdPowerRails();  // first: it keeps the board on
  startedMs = millis();
  pinMode(kPower, INPUT_PULLUP);
  pinMode(kUp, INPUT_PULLUP);
  pinMode(kDown, INPUT_PULLUP);
  Serial.begin(115200);
  Serial.setTxTimeoutMs(1);  // never wait for a computer that is not listening
  BatteryMonitor::configureCharger();  // the stock charging settings, as CrossFade sets them

  setenv("TZ", kTimeZone, 1);
  tzset();
  rtc.begin();
  clockFromRtc();
  store.begin("piccodash");  // from before it was called Doorink; a new name would lose everybody's settings
  if (store.getBytesLength("run") == sizeof run) store.getBytes("run", &run, sizeof run);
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
  if (wifiName.empty()) setUpWifi();
  else showDashboard();
  update(true);
  showDashboard();
}

void loop() {
  switch (waitForMinute()) {
    case Wake::Power: return onPress();
    case Wake::Up: return onUp();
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
