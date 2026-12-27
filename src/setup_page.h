#pragma once
#include <functional>
#include <string>

// The reader's own temporary Wi-Fi network with one page on it, for typing in the home Wi-Fi.
// Returns true with the answer, or false after five minutes or when `stop` says so.
bool askForWifi(const std::string& apName, const std::string& apPassword, const std::function<bool()>& stop,
                std::string& network, std::string& password);
