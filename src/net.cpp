#include "net.h"

#include <Arduino.h>
#include <WiFi.h>
#include <esp_crt_bundle.h>
#include <esp_http_client.h>
#include <esp_sntp.h>

#include "config.h"

namespace net {
namespace {
esp_http_client_handle_t client = nullptr;
constexpr size_t kMaxBody = 256 * 1024;

// Where the network was last time. Skips the scan, so the radio is on for less time.
uint8_t knownBssid[6];
int knownChannel = 0;

bool waitJoined(uint32_t ms) {
  const uint32_t start = millis();
  while (millis() - start < ms) {
    if (WiFi.status() == WL_CONNECTED) return true;
    delay(50);
  }
  return false;
}

esp_err_t onEvent(esp_http_client_event_t* e) {
  if (e->event_id != HTTP_EVENT_ON_DATA) return ESP_OK;
  auto& body = *static_cast<std::string*>(e->user_data);
  if (body.size() + e->data_len > kMaxBody) return ESP_FAIL;
  body.append(static_cast<const char*>(e->data), e->data_len);
  return ESP_OK;
}
}  // namespace

bool join(const std::string& network, const std::string& password) {
  WiFi.persistent(false);
  WiFi.setAutoReconnect(false);
  WiFi.mode(WIFI_STA);
  if (knownChannel) {
    WiFi.begin(network.c_str(), password.c_str(), knownChannel, knownBssid);
    if (waitJoined(5000)) return true;
    knownChannel = 0;
    WiFi.disconnect();
    delay(100);
  }
  WiFi.begin(network.c_str(), password.c_str());
  if (!waitJoined(15000)) return false;
  memcpy(knownBssid, WiFi.BSSID(), sizeof knownBssid);
  knownChannel = WiFi.channel();
  return true;
}

std::string address() { return WiFi.localIP().toString().c_str(); }

bool joined() { return WiFi.status() == WL_CONNECTED; }

void off() {
  closeConnection();
  WiFi.disconnect(true);
  WiFi.mode(WIFI_OFF);
}

bool syncClock() {
  sntp_set_sync_status(SNTP_SYNC_STATUS_RESET);
  configTzTime(dash::kTimeZone, "pool.ntp.org", "time.nist.gov");
  bool ok = false;
  for (int i = 0; i < 80 && !ok; i++) {
    delay(100);
    ok = sntp_get_sync_status() == SNTP_SYNC_STATUS_COMPLETED;
  }
  esp_sntp_stop();
  return ok;
}

bool get(const std::string& url, std::string& body) {
  body.clear();
  static std::string sink;  // outlives the connection, which is kept between requests to the same site
  if (!client) {
    esp_http_client_config_t c = {};
    c.url = url.c_str();
    c.crt_bundle_attach = esp_crt_bundle_attach;
    c.timeout_ms = 10000;
    c.event_handler = onEvent;
    c.user_data = &sink;
    c.user_agent = "doorink";
    c.buffer_size = 2048;
    c.buffer_size_tx = 1024;
    c.keep_alive_enable = true;
    client = esp_http_client_init(&c);
    if (!client) return false;
  } else if (esp_http_client_set_url(client, url.c_str()) != ESP_OK) {
    return false;
  }
  sink.clear();
  const esp_err_t err = esp_http_client_perform(client);
  const int status = esp_http_client_get_status_code(client);
  const bool ok = err == ESP_OK && status == 200 && esp_http_client_is_complete_data_received(client);
  Serial.printf("[net] %d, %u bytes%s%s\n", status, static_cast<unsigned>(sink.size()), ok ? "" : ", ", ok ? "" : esp_err_to_name(err));
  if (!ok) closeConnection();
  body.swap(sink);
  return ok;
}

Fetched stream(const std::string& url, std::string& version, const std::function<void(const char*, size_t)>& piece) {
  std::string label;
  esp_http_client_config_t c = {};
  c.url = url.c_str();
  c.crt_bundle_attach = esp_crt_bundle_attach;
  c.timeout_ms = 10000;
  c.user_agent = "doorink";
  c.buffer_size = 4096;
  c.buffer_size_tx = 1024;
  c.user_data = &label;
  c.event_handler = [](esp_http_client_event_t* e) {
    if (e->event_id == HTTP_EVENT_ON_HEADER && !strcasecmp(e->header_key, "ETag"))
      *static_cast<std::string*>(e->user_data) = e->header_value;
    return ESP_OK;
  };
  esp_http_client_handle_t h = esp_http_client_init(&c);
  if (!h) return Fetched::Failed;
  const uint32_t start = millis();
  size_t total = 0;
  int status = 0;
  Fetched result = Fetched::Failed;
  for (int hop = 0; hop < 4; hop++) {
    label.clear();
    if (esp_http_client_open(h, 0) != ESP_OK || esp_http_client_fetch_headers(h) < 0) break;
    status = esp_http_client_get_status_code(h);
    if (status == 301 || status == 302 || status == 303 || status == 307 || status == 308) {
      if (esp_http_client_set_redirection(h) != ESP_OK) break;
      esp_http_client_close(h);
      continue;
    }
    if (status != 200) break;
    if (!label.empty() && label == version) {
      result = Fetched::Unchanged;
      break;
    }
    static char buffer[4096];
    for (;;) {
      const int n = esp_http_client_read(h, buffer, sizeof buffer);
      if (n < 0 || millis() - start > 30000 || total > 8 * 1024 * 1024) break;  // too slow or too big: give up
      if (n == 0) {
        if (esp_http_client_is_complete_data_received(h)) {
          result = Fetched::Read;
          version = label;
        }
        break;
      }
      piece(buffer, n);
      total += n;
    }
    break;
  }
  esp_http_client_cleanup(h);
  // Never the address: it is private.
  Serial.printf("[net] %d, %u bytes, %s in %lu ms\n", status, static_cast<unsigned>(total),
                result == Fetched::Read ? "read" : result == Fetched::Unchanged ? "unchanged" : "FAILED",
                static_cast<unsigned long>(millis() - start));
  return result;
}

void closeConnection() {
  if (client) esp_http_client_cleanup(client);
  client = nullptr;
}
}  // namespace net
