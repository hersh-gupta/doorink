#pragma once
// Small things the files in here share.
#include <ctime>
#include <string>
#include <vector>

#include "dash.h"

namespace dash {

struct tm localTime(time_t t);
time_t midnight(time_t now, int daysAhead);
void sortByTime(std::vector<Departure>& v);
std::string coordinate(int hundredths);          // 4236 is "42.36"
std::string clockFace(int hour, int minute);     // "2:44" or "14:44", as the settings say
bool has(const std::vector<std::string>& v, const std::string& s);
bool has(const std::vector<Departure>& v, const std::string& trip);

}  // namespace dash
