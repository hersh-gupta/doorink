#include "phone_server.h"

#include <Arduino.h>
#include <ESPmDNS.h>
#include <WiFi.h>
#include <esp_http_server.h>

#include <atomic>

extern const char kPage[] asm("_binary_web_phone_html_start");
extern const char kPageEnd[] asm("_binary_web_phone_html_end");

namespace {
constexpr size_t kMaxBody = 8 * 1024;

struct Session {
  dash::PhonePage& page;
  std::atomic<uint32_t> last;  // when somebody with the code last used it
};

void headers(httpd_req_t* r) {
  httpd_resp_set_hdr(r, "Cache-Control", "no-store");
  httpd_resp_set_hdr(r, "X-Content-Type-Options", "nosniff");
  httpd_resp_set_hdr(r, "Referrer-Policy", "no-referrer");
  httpd_resp_set_hdr(r, "Content-Security-Policy",
                     "default-src 'none'; script-src 'unsafe-inline'; style-src 'unsafe-inline'; "
                     "connect-src 'self' https://geocoding-api.open-meteo.com; form-action 'none'; frame-ancestors 'none'; base-uri 'none'");
}

esp_err_t sendPage(httpd_req_t* r) {
  headers(r);
  httpd_resp_set_type(r, "text/html; charset=utf-8");
  return httpd_resp_send(r, kPage, kPageEnd - kPage - 1);  // without the closing zero
}

esp_err_t answer(httpd_req_t* r) {
  auto& s = *static_cast<Session*>(r->user_ctx);
  if (r->content_len > kMaxBody) return httpd_resp_send_err(r, HTTPD_413_CONTENT_TOO_LARGE, nullptr);
  std::string body(r->content_len, 0);
  for (size_t got = 0; got < body.size();) {
    const int n = httpd_req_recv(r, &body[got], body.size() - got);
    if (n <= 0) return ESP_FAIL;  // the phone went away: close this connection
    got += n;
  }
  char code[16] = "";
  if (httpd_req_get_hdr_value_str(r, "X-Code", code, sizeof code) == ESP_ERR_HTTPD_RESULT_TRUNC) strcpy(code, "wrong");
  const auto a = s.page.handle(r->uri, code, body);
  if (a.status != 403) s.last = millis();
  headers(r);
  httpd_resp_set_type(r, "application/json");
  httpd_resp_set_status(r, a.status == 200 ? "200 OK" : a.status == 400 ? "400 Bad Request" : a.status == 403 ? "403 Forbidden" : "404 Not Found");
  return httpd_resp_send(r, a.json.data(), a.json.size());
}
}  // namespace

bool servePhonePage(dash::PhonePage& page, const std::function<bool()>& stop) {
  Session session{page, {millis()}};
  httpd_config_t c = HTTPD_DEFAULT_CONFIG();
  c.stack_size = 16 * 1024;  // trying a calendar makes a secure connection from inside an answer
  c.max_req_hdr_len = 4096;  // the usual 1024 is close to what Chrome sends
  c.max_open_sockets = 5;    // phones open spare connections
  c.lru_purge_enable = true;
  c.uri_match_fn = httpd_uri_match_wildcard;
  httpd_handle_t server = nullptr;
  if (httpd_start(&server, &c) != ESP_OK) return false;
  const httpd_uri_t home = {.uri = "/", .method = HTTP_GET, .handler = sendPage, .user_ctx = &session};
  const httpd_uri_t api = {.uri = "/api/*", .method = HTTP_POST, .handler = answer, .user_ctx = &session};
  httpd_register_uri_handler(server, &home);
  httpd_register_uri_handler(server, &api);
  MDNS.begin("doorink");  // doorink.local, on phones that know how to look it up

  const uint32_t start = millis();
  while (!page.saved() && !page.locked() && !stop() && WiFi.status() == WL_CONNECTED &&
         millis() - session.last < 5 * 60 * 1000 && millis() - start < 30 * 60 * 1000)
    delay(20);
  if (page.saved() || page.locked()) delay(800);  // let the last answer reach the phone
  MDNS.end();
  httpd_stop(server);  // waits for an answer that is under way, which uses `page`
  return true;
}
