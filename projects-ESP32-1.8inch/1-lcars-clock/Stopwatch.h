#pragma once
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

// Stopwatch logic with no Arduino dependency, so tests.cpp can run it on a PC.
// Times are millis() values; the sketch passes the moment the finger touched.
namespace stopwatch {

constexpr uint32_t MAX_MS = 100UL * 3600 * 1000 - 10;  // Shows up to 99:59:59.99.

struct Stopwatch {
  bool running = false;
  uint32_t accumulatedMs = 0;  // Time banked before the current run.
  uint32_t startedMs = 0;      // millis() when the current run started.
  uint32_t lapStartMs = 0;     // Elapsed time at which the current lap began.
  uint32_t lastLapMs = 0;      // Length of the last completed lap.
  int lapCount = 0;            // Completed laps.

  uint32_t elapsed(uint32_t now) const {
    uint32_t e = accumulatedMs + (running ? now - startedMs : 0);
    return e > MAX_MS ? MAX_MS : e;
  }
  uint32_t currentLap(uint32_t now) const { return elapsed(now) - lapStartMs; }

  void startStop(uint32_t now) {
    if (running) {
      accumulatedMs = elapsed(now);
      running = false;
    } else {
      startedMs = now;
      running = true;
    }
  }

  // While running: record a lap. While stopped: reset to zero.
  void lapOrReset(uint32_t now) {
    if (running) {
      uint32_t total = elapsed(now);
      lastLapMs = total - lapStartMs;
      lapStartMs = total;
      lapCount++;
    } else {
      *this = Stopwatch();
    }
  }
};

struct Parts { int hours, minutes, seconds, centis; };

inline Parts split(uint32_t ms) {
  Parts p;
  p.centis = int(ms / 10 % 100);
  p.seconds = int(ms / 1000 % 60);
  p.minutes = int(ms / 60000 % 60);
  p.hours = int(ms / 3600000);
  return p;
}

// "LAP 03 01:23.45", or "LAP 03 1:23:45" once a lap passes an hour.
inline void formatLap(char* out, size_t size, int number, uint32_t ms) {
  Parts p = split(ms);
  if (p.hours)
    snprintf(out, size, "LAP %02d %d:%02d:%02d", number % 100, p.hours, p.minutes, p.seconds);
  else
    snprintf(out, size, "LAP %02d %02d:%02d.%02d", number % 100, p.minutes, p.seconds, p.centis);
}

}  // namespace stopwatch
