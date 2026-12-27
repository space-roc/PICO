#pragma once
#include <stdint.h>
#include "WatchFace.h"

// Events from the touch and knob tasks, handled in loop(). In a header so
// Arduino's generated function declarations can see the type.
enum class EventType : uint8_t { Swipe, Tap, Knob };

struct InputEvent {
  EventType type;
  face::Slide direction;  // Swipe: the way the finger moved.
  int16_t x, y;           // Tap: screen position.
  int8_t step;            // Knob: +1 or -1.
  uint32_t ms;            // When it happened (tap: finger down).
};
