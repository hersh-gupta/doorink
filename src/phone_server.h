#pragma once
#include <functional>

#include "phone.h"

// Serves the phone page on the home Wi-Fi, which must be joined already. Returns when it was saved, when `stop` says
// so, after five minutes without use, half an hour in all, or five wrong codes.
// False when it could not start.
bool servePhonePage(dash::PhonePage& page, const std::function<bool()>& stop);
