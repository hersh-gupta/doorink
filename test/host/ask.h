#pragma once
// Asks a real service from a PC, with curl, in place of the reader's src/net.cpp. The addresses come from lib/dash, which
// leaves nothing in them that a shell would read.
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <string>

inline bool ask(const std::string& url, const std::function<void(const char*, size_t)>& piece) {
  const char* agent = getenv("AGENT");  // who is asking; Transitous wants to know
#ifdef _WIN32
  FILE* p = _popen(("curl -s -f -m 30 -A \"" + std::string(agent ? agent : "doorink-test") + "\" \"" + url + "\"").c_str(), "rb");
#else
  FILE* p = popen(("curl -s -f -m 30 -A \"" + std::string(agent ? agent : "doorink-test") + "\" \"" + url + "\"").c_str(), "r");
#endif
  if (!p) return false;
  char b[4096];
  for (size_t n; (n = fread(b, 1, sizeof b, p));) piece(b, n);
#ifdef _WIN32
  return _pclose(p) == 0;
#else
  return pclose(p) == 0;
#endif
}
