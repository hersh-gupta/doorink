#pragma once
// The MBTA's own service: a backup for its stops, for when Transitous does not answer. Left out of ordinary builds.
#include "dash.h"

#ifndef DOORINK_MBTA
#define DOORINK_MBTA 0
#endif

#if DOORINK_MBTA
namespace dash {

bool fromMbta(const LineConfig& l);
std::string predictionsUrl(const LineConfig& l);
std::string schedulesUrl(const LineConfig& l, time_t now);
std::string alertsUrl();
std::string plannedUrl();
std::string accessUrl();

// Stops saved before Transitous have the MBTA's own ids. Gives them the ones they have now.
void fromOldSettings(LineConfig& l);

// Each returns false, leaving the result alone, when the text is not a valid answer.
bool parsePredictions(const std::string& json, Departures& out);
// Into out.timetable, leaving the live times alone.
bool parseSchedules(const std::string& json, Departures& out);
// The alerts in force now. With daysAhead, only those that are not yet, but will be before that many midnights.
bool parseAlerts(const std::string& json, time_t now, std::vector<Alert>& out, int daysAhead = 0);
// After new live times: keeps the timetable, and remembers which trips are missing now because they have passed.
void carryOver(Departures& d, const Departures& before, time_t now);

}  // namespace dash
#endif
