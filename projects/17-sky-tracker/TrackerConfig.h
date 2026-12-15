#pragma once
#include "Pointing.h"

constexpr double OBSERVER_LATITUDE=54.0;
constexpr double OBSERVER_LONGITUDE=-1.2; // West is negative.
constexpr double OBSERVER_HEIGHT_METRES=0.0; // Approximation; edit if known.
constexpr float FIELD_OF_VIEW_DEGREES=80.0f; // Across the round display diameter.

// Screen is a window: display toward your eyes, back toward the sky.
// Corrected from -Z after the physical board showed inverted elevation.
// Screen-up/right are learned during upright calibration, handling the IMU's
// in-plane mounting angle rather than assuming its X/Y match the display.
constexpr Vec3 SCREEN_FORWARD{0,0,1};
constexpr bool SHOW_BELOW_HORIZON=true;
