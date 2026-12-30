#pragma once
#include <stdint.h>

// POSIX time zone for the UK: GMT in winter, BST (UTC+1) from 01:00 UTC on the
// last Sunday in March until 02:00 BST on the last Sunday in October.
constexpr const char* TIMEZONE = "GMT0BST,M3.5.0/1,M10.5.0";
constexpr const char* NTP_SERVER_1 = "pool.ntp.org";
constexpr const char* NTP_SERVER_2 = "time.google.com";

constexpr uint32_t RESYNC_HOURS = 6;          // Wi-Fi is off between syncs.
constexpr uint32_t RETRY_MINUTES = 15;        // After a failed attempt.
constexpr uint32_t WIFI_TIMEOUT_SECONDS = 30; // Per attempt.
constexpr long STALE_AFTER_SECONDS = 24L * 3600; // Link block turns red after this.

constexpr int BACKLIGHT_PERCENT = 50;         // Screen brightness, 0-100.
constexpr bool START_IN_UTC = false;          // BOOT short press toggles.

// Touch orientation. If swipes go the wrong way or taps miss the buttons,
// flip the matching axis (swap first if left/right swipes act as up/down).
// Serial "D" prints each stroke's coordinates.
constexpr bool TOUCH_SWAP_XY = false;
constexpr bool TOUCH_FLIP_X = false;
constexpr bool TOUCH_FLIP_Y = false;

// The knob never changes screens. On the sky screen it zooms (+1 zooms in);
// elsewhere its clicks reach onKnobTurn() unused. Set true to swap which way
// counts as +1.
constexpr bool KNOB_REVERSE = false;

// Where you are, for the sky screen (same values as projects/17-sky-tracker).
// One degree of error moves a planet by about a degree, so a rough location
// is fine.
constexpr double OBSERVER_LATITUDE = 54.0;       // North is positive.
constexpr double OBSERVER_LONGITUDE = -1.2;      // West is negative.
constexpr double OBSERVER_HEIGHT_METRES = 0.0;   // Approximation; edit if known.
constexpr uint32_t SKY_UPDATE_SECONDS = 5;       // How often positions are recomputed.

// Starlink screen. Orbits come from CelesTrak over Wi-Fi and are kept in
// flash. They are downloaded again when this old (CelesTrak publishes new ones
// about every 2 hours; Starlinks manoeuvre, so a day-old set is still good to
// a fraction of a degree but drifts after that).
constexpr uint32_t SAT_REFRESH_HOURS = 12;
constexpr uint32_t SAT_PASS_SECONDS = 30;     // Start a new SGP4 pass this often (or when the last ends).
constexpr uint32_t WIFI_MAX_ON_SECONDS = 300; // Wi-Fi is turned off after this, whatever is running.
