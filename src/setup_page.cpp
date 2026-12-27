#include "setup_page.h"

#include <Arduino.h>
#include <DNSServer.h>
#include <WebServer.h>
#include <WiFi.h>

#include <set>

namespace {
String escape(const String& s) {
  String r;
  for (const char c : s) {
    if (c == '&') r += "&amp;";
    else if (c == '<') r += "&lt;";
    else if (c == '"') r += "&quot;";
    else r += c;
  }
  return r;
}

constexpr char kTop[] PROGMEM = R"(<!DOCTYPE html><html lang="en"><meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1"><title>Doorink Wi-Fi</title><style>
body{font:18px system-ui,sans-serif;max-width:26em;margin:0 auto;padding:24px;color:#000;background:#fff}
label{display:block;margin:20px 0 6px;font-weight:600}
input,button{font:inherit;width:100%;box-sizing:border-box;padding:14px;border:2px solid #000;border-radius:6px;background:#fff;color:#000}
button{margin-top:28px;background:#000;color:#fff;font-weight:700}</style><h1>Doorink Wi-Fi</h1>)";
}  // namespace

bool askForWifi(const std::string& apName, const std::string& apPassword, const std::function<bool()>& stop,
                std::string& network, std::string& password) {
  WiFi.persistent(false);
  WiFi.mode(WIFI_AP_STA);
  std::set<String> names;
  for (int i = 0, n = WiFi.scanNetworks(); i < n; i++)
    if (WiFi.SSID(i).length()) names.insert(WiFi.SSID(i));
  WiFi.scanDelete();
  WiFi.mode(WIFI_AP);
  if (!WiFi.softAP(apName.c_str(), apPassword.c_str(), 1, 0, 2)) return false;

  DNSServer dns;
  dns.start(53, "*", WiFi.softAPIP());  // every address leads here, so the phone opens the page by itself
  WebServer server(80);
  bool answered = false;
  uint32_t last = millis();

  const auto page = [&] {
    last = millis();
    String h = FPSTR(kTop);
    h += F("<form method=post action=/save><label for=n>Network</label><input id=n name=n list=l maxlength=32 required "
           "autocapitalize=off autocorrect=off><datalist id=l>");
    for (const String& n : names) h += "<option value=\"" + escape(n) + "\">";
    h += F("</datalist><label for=p>Password</label><input id=p name=p type=password maxlength=63 autocomplete=off>"
           "<button>Save to reader</button></form><p>The reader keeps this to itself. It only works with 2.4 GHz Wi-Fi.</p>");
    server.sendHeader("Cache-Control", "no-store");
    server.send(200, "text/html", h);
  };
  server.on("/save", HTTP_POST, [&] {
    network = server.arg("n").c_str();
    password = server.arg("p").c_str();
    if (network.empty() || network.size() > 32 || password.size() > 63) return page();
    server.send(200, "text/html", String(FPSTR(kTop)) + F("<p>Saved. Look at the reader: it is trying your Wi-Fi now.</p>"));
    answered = true;
  });
  server.onNotFound(page);
  server.begin();
  while (!answered && millis() - last < 5 * 60 * 1000 && !stop()) {
    dns.processNextRequest();
    server.handleClient();
    delay(2);
  }
  if (answered) delay(800);  // let the last page reach the phone
  server.stop();
  dns.stop();
  WiFi.softAPdisconnect(true);
  WiFi.mode(WIFI_OFF);
  return answered;
}
