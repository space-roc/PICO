#pragma once
#include <stdint.h>
#include <stdio.h>

// Countdown timer with no Arduino dependency (tests.cpp runs it on a PC).
// All times are millis() values; differences are unsigned, so a timer
// survives millis() wrapping after 49 days.
namespace countdown {

constexpr uint32_t MAX_MS = (99u * 3600u + 59u * 60u + 59u) * 1000u;  // 99:59:59.
enum Field : int { HOURS, MINUTES, SECONDS, FIELD_COUNT };

struct Countdown {
  uint32_t setMs = 5 * 60 * 1000;  // The time set with the knob.
  uint32_t leftMs = 5 * 60 * 1000; // Time left while not running.
  uint32_t endMs = 0;              // millis() when it reaches zero, while running.
  bool running = false;
  bool finished = false;           // Reached zero; the alarm is on until dismissed.

  uint32_t remaining(uint32_t now) const {
    if (!running) return leftMs;
    int32_t left = int32_t(endMs - now);
    return left > 0 ? uint32_t(left) : 0;
  }
  bool paused() const { return !running && !finished && leftMs != setMs; }
  bool canStart() const { return !running && !finished && leftMs > 0; }

  // Knob: change one field of the set time by steps, wrapping within the
  // field (hours 0-99, minutes and seconds 0-59). Only while stopped; it
  // also clears a paused countdown back to the new set time.
  void adjust(int field, int steps) {
    if (running) return;
    int h = int(setMs / 3600000u), m = int(setMs / 60000u % 60), s = int(setMs / 1000u % 60);
    auto wrap = [](int v, int n) { return ((v % n) + n) % n; };
    if (field == HOURS) h = wrap(h + steps, 100);
    else if (field == MINUTES) m = wrap(m + steps, 60);
    else s = wrap(s + steps, 60);
    setMs = (uint32_t(h) * 3600u + uint32_t(m) * 60u + uint32_t(s)) * 1000u;
    leftMs = setMs;
    finished = false;
  }

  // START / PAUSE / RESUME.
  void startPause(uint32_t now) {
    if (running) {
      leftMs = remaining(now);
      running = false;
    } else if (canStart()) {
      endMs = now + leftMs;
      running = true;
    }
  }

  // RESET: back to the set time; also silences the alarm.
  void reset() {
    running = false;
    finished = false;
    leftMs = setMs;
  }

  // Call often. Returns true once, at the moment the countdown reaches zero.
  bool update(uint32_t now) {
    if (!running || remaining(now) > 0) return false;
    running = false;
    finished = true;
    leftMs = 0;
    return true;
  }
};

struct Parts { int hours, minutes, seconds; };

// Whole seconds shown, rounded up, so the display reaches 00:00:00 exactly
// when the time is up rather than a second early.
inline Parts split(uint32_t ms) {
  uint32_t s = (ms + 999) / 1000;
  return {int(s / 3600), int(s / 60 % 60), int(s % 60)};
}

inline void format(char* out, size_t size, uint32_t ms) {
  Parts p = split(ms);
  snprintf(out, size, "%02d:%02d:%02d", p.hours, p.minutes, p.seconds);
}

}  // namespace countdown
