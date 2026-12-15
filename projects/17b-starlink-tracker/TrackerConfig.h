#pragma once
#include "Pointing.h"

constexpr double OBSERVER_LATITUDE=54.0;
constexpr double OBSERVER_LONGITUDE=-1.2; // West is negative.
constexpr double OBSERVER_HEIGHT_METRES=0.0; // Approximation; edit if known.
constexpr float FIELD_OF_VIEW_OPTIONS[]={22.5f,45.0f,90.0f,180.0f}; // Circular diameter.
constexpr unsigned INITIAL_FOV_INDEX=2; // Start at 90 degrees.

// Screen is a window: display toward your eyes, back toward the sky.
// Corrected from -Z after the physical board showed inverted elevation.
// Screen-up/right are learned during upright calibration, handling the IMU's
// in-plane mounting angle rather than assuming its X/Y match the display.
constexpr Vec3 SCREEN_FORWARD{0,0,1};
constexpr bool SHOW_BELOW_HORIZON=true;
constexpr unsigned MAX_CATALOG_SATELLITES=20000;
constexpr unsigned POSITION_REFRESH_PAUSE_SECONDS=10; // After each complete sweep.
constexpr unsigned CATALOG_WORK_BUDGET_MS=12; // Yield to IMU/display between batches.
constexpr unsigned DISPLAY_FRAME_MS=200; // 5 FPS: discovery is the priority.
constexpr unsigned MAX_POSITION_AGE_SECONDS=300; // Explicitly aged snapshots, not live interpolation.
constexpr double MAX_ORBIT_AGE_DAYS=7.0; // Older elements are hidden, not extrapolated indefinitely.
constexpr unsigned ORBIT_REFRESH_SECONDS=7200;
