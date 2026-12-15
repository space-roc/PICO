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

constexpr int BACKLIGHT_PERCENT = 35;
constexpr bool START_IN_UTC = false;          // BOOT short press toggles.

// Touch orientation, used only to pick which way the faces slide. If a swipe
// slides the wrong way, flip the matching axis (swap first if left/right
// swipes slide up/down). Serial "D" prints each stroke's coordinates.
constexpr bool TOUCH_SWAP_XY = false;
constexpr bool TOUCH_FLIP_X = false;
constexpr bool TOUCH_FLIP_Y = false;
