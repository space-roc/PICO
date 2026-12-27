#pragma once
#include <math.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

// Calendar helpers with no Arduino dependency, so tests.cpp can run them on a PC.
namespace chrono_util {

inline bool isLeap(int year) { return (year % 4 == 0 && year % 100 != 0) || year % 400 == 0; }
inline int daysInYear(int year) { return isLeap(year) ? 366 : 365; }

inline int weeksInIsoYear(int year) {
  auto p = [](int y) { return (y + y / 4 - y / 100 + y / 400) % 7; };
  return (p(year) == 4 || p(year - 1) == 3) ? 53 : 52;
}

// yday0: 0 = 1 January. wday: 0 = Sunday (as in struct tm).
inline int isoWeek(int year, int yday0, int wday) {
  int isoDay = wday == 0 ? 7 : wday;
  int week = (yday0 + 1 - isoDay + 10) / 7;
  if (week < 1) return weeksInIsoYear(year - 1);
  if (week > weeksInIsoYear(year)) return 1;
  return week;
}

// Fan formula: 1000 units per year, counted from 2000 (see LCARS_SCHEMA.md).
inline double stardate(int year, int yday0, int hour, int minute, int second) {
  double day = yday0 + (hour * 3600 + minute * 60 + second) / 86400.0;
  return (year - 2000) * 1000.0 + day * 1000.0 / daysInYear(year);
}

inline void formatStardate(char* out, size_t size, double value) {
  snprintf(out, size, "%.1f", floor(value * 10.0) / 10.0);
}

enum class Link : uint8_t { Off, Syncing, Synced, Stale };

// Stale covers "configured but never synced" (a failed attempt) and old syncs.
inline Link linkState(bool configured, bool syncing, bool synced, long ageSeconds, long staleAfter) {
  if (!configured) return Link::Off;
  if (syncing) return Link::Syncing;
  if (!synced || ageSeconds < 0 || ageSeconds > staleAfter) return Link::Stale;
  return Link::Synced;
}

// millis() style deadline check that survives the 49-day wrap.
inline bool reached(uint32_t now, uint32_t deadline) { return int32_t(now - deadline) >= 0; }

}  // namespace chrono_util
