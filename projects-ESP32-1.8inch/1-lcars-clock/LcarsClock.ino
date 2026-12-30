#include <Arduino.h>
#include <esp_heap_caps.h>
#include <esp_lcd_panel_io.h>
#include <esp_lcd_panel_ops.h>
#include <freertos/FreeRTOS.h>
#include <freertos/idf_additions.h>
#include <freertos/queue.h>
#include <freertos/semphr.h>
#include <Preferences.h>
#include <WiFi.h>
#include <esp_random.h>
#include <esp_sntp.h>
#include <sys/time.h>
#include "InputEvent.h"
#include "KnobBoard.h"
#include "SkyPositions.h"
#include "WatchConfig.h"
#include "WatchFace.h"
#include "SatService.h"
#include "wifi_secrets.h"

// LCARS-style clock, stopwatch, countdown timer, sky map, Starlink tracker and
// Star Trek facts for the Waveshare ESP32-S3-Knob-Touch-LCD-1.8.
// Ported from projects/18-star-trek-lcars (ESP32-S3-Touch-LCD-1.46B).
// Time comes from NTP over Wi-Fi (every RESYNC_HOURS) or from USB (set-time.ps1).
//
// Screens: swipe up from any app for the rotary menu, tap an app to open it,
// swipe down to go back. In the clock, swipe left or right for the other face.
// The knob does not change screens: on the sky and Starlink screens it zooms,
// on the timer it sets the time (onKnobTurn()).
static_assert(face::SIZE == board::WIDTH && face::SIZE == board::HEIGHT, "Face and panel sizes differ");
constexpr uint32_t STILL_FRAME_MS = 100;    // Digital clock, menu, stopped stopwatch.
constexpr uint32_t MOVING_FRAME_MS = 50;    // Sweeping second hand, running stopwatch.
constexpr uint32_t SATS_FRAME_MS = 200;     // Starlink screen: the dots move smoothly at 5 frames a second.
constexpr uint32_t SLIDE_MS = 320;          // Length of the slide animation.
constexpr size_t FRAME_BYTES = size_t(face::SIZE) * face::SIZE * sizeof(uint16_t);
constexpr size_t STRIP_BYTES = size_t(face::SIZE) * board::STRIP_ROWS * sizeof(uint16_t);
static_assert(face::SIZE % board::STRIP_ROWS == 0, "Strips must cover the frame exactly");

Preferences settings;  // Remembers the chosen clock face across power-offs.
bool analogueFace = false;
face::View view = face::View::Digital;   // Screen showing now.
int currentApp = face::MENU_CLOCK;       // App to return to from the menu.
stopwatch::Stopwatch stopwatchState;     // Keeps running while other screens show.
countdown::Countdown countdownState;     // So does the countdown.
int timerField = countdown::MINUTES;     // Field the knob sets on the timer screen.
uint32_t alarmStartedMs = 0, nextBuzzMs = 0;
constexpr uint32_t ALARM_BUZZ_EVERY_MS = 2000, ALARM_BUZZ_FOR_MS = 60000;

// Sky and Starlink screens: where each points (set by drags, taps and the
// knob) and its STARS button. Both start on the whole sky, north at the top.
struct Aim {
  float az = 180, alt = 90, fov = sky::FOV_MAX;
  bool stars = true;
};
Aim skyAim, satAim{180, 90, sky::FOV_MAX, false};
bool skyLike(face::View v) { return v == face::View::Sky || v == face::View::Sats; }
Aim& aim() { return view == face::View::Sats ? satAim : skyAim; }

// Starlink screen: the satellite being tracked (catalogue number, 0 = none).
uint32_t satTracked = 0;
int satTrackedIndex = -1;
volatile bool satWifiWanted = false, satWifiGaveUp = false, satDownloadNow = false;  // See SatService.h.

int factIndex = 0;  // Facts screen.

face::View clockView() { return analogueFace ? face::View::Analogue : face::View::Digital; }
face::View appView(int app) {
  if (app == face::MENU_STOPWATCH) return face::View::Stopwatch;
  if (app == face::MENU_SKY) return face::View::Sky;
  if (app == face::MENU_TIMER) return face::View::Timer;
  if (app == face::MENU_SATS) return face::View::Sats;
  if (app == face::MENU_FACTS) return face::View::Facts;
  return clockView();
}


// Display pipeline: the main loop draws into one frame buffer (in PSRAM)
// while the display task sends the other to the panel. The display task
// copies each strip of rows into a small internal-RAM DMA buffer and sends
// it, copying the next strip while the previous one is on the wire.
// Frames are drawn in the panel's byte order (face::panelByteSwap).
esp_lcd_panel_handle_t panel = nullptr;
uint16_t* frameBuffer[2];
uint16_t* stripBuffer[2];                    // Internal RAM, DMA-capable.
uint16_t *slideFrom, *slideTo;               // Snapshots for the slide.
SemaphoreHandle_t stripDone, bufferFree[2];
QueueHandle_t sendQueue;
int backIndex = 0, shownIndex = 0;
volatile uint32_t lastSendUs = 0;
face::Renderer renderer;  // Caches each face's static layer; see WatchFace.h.

volatile bool syncArrived = false;  // Set by the SNTP callback (another task).
volatile bool clockReady = false;   // Read by the sky task.
bool wifiActive = false, everSynced = false, showUtc = START_IN_UTC;
bool ntpPending = false;  // This Wi-Fi session is still waiting for the time.
face::Source source = face::Source::None;
uint32_t wifiStartedMs = 0, nextSyncMs = 0;
time_t lastSyncEpoch = 0;
char notice[32] = "";
uint32_t noticeUntil = 0;
volatile bool debugOutput = false;  // Serial "D" toggles touch/knob/frame reports.

// Called from the SPI interrupt when a strip has been sent.
bool stripSent(esp_lcd_panel_io_handle_t, esp_lcd_panel_io_event_data_t*, void*) {
  BaseType_t wake = pdFALSE;
  xSemaphoreGiveFromISR(stripDone, &wake);
  return wake == pdTRUE;
}

void waitForStrip() {
  if (xSemaphoreTake(stripDone, pdMS_TO_TICKS(1000)) != pdTRUE) {
    Serial.println("LCD transfer timeout; reset required.");
    for (;;) vTaskDelay(pdMS_TO_TICKS(1000));
  }
}

void displayTask(void*) {
  for (;;) {
    int index;
    if (xQueueReceive(sendQueue, &index, portMAX_DELAY) != pdTRUE) continue;
    uint32_t t0 = micros();
    const uint16_t* frame = frameBuffer[index];
    bool inFlight = false;
    for (int y = 0, s = 0; y < face::SIZE; y += board::STRIP_ROWS, s ^= 1) {
      // stripBuffer[s] is free: the strip in flight (if any) uses the other one.
      memcpy(stripBuffer[s], frame + y * face::SIZE, STRIP_BYTES);
      if (inFlight) waitForStrip();
      esp_lcd_panel_draw_bitmap(panel, 0, y, face::SIZE, y + board::STRIP_ROWS, stripBuffer[s]);
      inFlight = true;
    }
    waitForStrip();
    lastSendUs = micros() - t0;
    xSemaphoreGive(bufferFree[index]);
  }
}

// Waits until the back buffer has finished sending, then returns it to draw in.
uint16_t* backBuffer() {
  xSemaphoreTake(bufferFree[backIndex], portMAX_DELAY);
  return frameBuffer[backIndex];
}

// Hands the back buffer to the display task and swaps buffers.
void showBackBuffer() {
  xQueueSend(sendQueue, &backIndex, portMAX_DELAY);
  shownIndex = backIndex;
  backIndex ^= 1;
}

void showNotice(const char* text) {
  strncpy(notice, text, sizeof notice - 1);
  noticeUntil = millis() + 2500;
}

// ---- Time synchronisation -------------------------------------------------

bool wifiConfigured() { return strlen(WIFI_SSID) > 0; }

void timeReceived(struct timeval*) { syncArrived = true; }

void startSync() {
  if (!wifiConfigured() || wifiActive) return;
  syncArrived = false;
  WiFi.mode(WIFI_STA);
  WiFi.begin(WIFI_SSID, WIFI_PASSWORD);
  sntp_set_time_sync_notification_cb(timeReceived);
  configTzTime(TIMEZONE, NTP_SERVER_1, NTP_SERVER_2);
  wifiStartedMs = millis();
  wifiActive = true;
  ntpPending = true;
  Serial.println("Wi-Fi on: requesting NTP time.");
}

void stopWifi() {
  esp_sntp_stop();
  WiFi.disconnect(true);
  WiFi.mode(WIFI_OFF);
  wifiActive = false;
}

// Wi-Fi is on only while something needs it: the time sync, or a Starlink
// download (satWifiWanted, from the satellite task). It goes off when both
// are done, or after WIFI_MAX_ON_SECONDS whatever is running.
void pollSync() {
  uint32_t now = millis();
  if (wifiActive) {
    bool late = now - wifiStartedMs > WIFI_TIMEOUT_SECONDS * 1000UL;
    if (ntpPending && syncArrived) {
      ntpPending = false;
      clockReady = everSynced = true;
      source = face::Source::Ntp;
      lastSyncEpoch = time(nullptr);
      nextSyncMs = now + RESYNC_HOURS * 3600000UL;
      Serial.println("TIME OK: NTP synchronised.");
      showNotice("NTP SYNC COMPLETE");
    } else if (ntpPending && late) {
      ntpPending = false;
      nextSyncMs = now + RETRY_MINUTES * 60000UL;
      Serial.println("Wi-Fi time unavailable; will retry. USB time still works (set-time.ps1).");
      showNotice("NTP SYNC FAILED");
    }
    if (satWifiWanted && late && WiFi.status() != WL_CONNECTED) satWifiGaveUp = true;
    // A few seconds' grace once nothing needs it: the satellite task asks for
    // a download as soon as the first time sync sets the clock.
    static uint32_t lastNeededMs = 0;
    if (ntpPending || satWifiWanted) lastNeededMs = now;
    if (now - lastNeededMs > 3000) {
      stopWifi();
      Serial.println("Wi-Fi off until next needed.");
    } else if (now - wifiStartedMs > WIFI_MAX_ON_SECONDS * 1000UL) {
      satWifiGaveUp = true;
      stopWifi();
      Serial.println("Wi-Fi on too long; turned off.");
    }
  } else if (wifiConfigured() && (chrono_util::reached(now, nextSyncMs) || satWifiWanted)) {
    startSync();
  }
}

// ---- Sky positions --------------------------------------------------------
//
// Astronomy Engine takes tens of milliseconds for the nine bodies, so a
// low-priority task on core 0 recomputes them every SKY_UPDATE_SECONDS and
// publishes the result; buildState() copies it under a spinlock.

struct SkySnapshot {
  bool valid = false;
  uint32_t computedMs = 0;
  float az[face::SKY_BODIES] = {}, alt[face::SKY_BODIES] = {};
  bool starsValid = false;
  float starMatrix[9] = {};  // J2000 to east/north/up, for the stars.
  bool sunValid = false;
  float sunTeme[3] = {};     // Unit vector to the Sun, for satellite shadows.
  uint32_t generation = 0;   // Counts updates, so the sky picture is redrawn.
};
SkySnapshot skyShared;
portMUX_TYPE skyLock = portMUX_INITIALIZER_UNLOCKED;
constexpr uint32_t SKY_STALE_MS = 3 * SKY_UPDATE_SECONDS * 1000;  // Hide positions older than this.

void skyTask(void*) {
  static SkyPositions positions;  // Static: keeps the task stack small.
  uint32_t lastMs = 0;
  bool done = false;
  for (;;) {
    uint32_t now = millis();
    if (clockReady && (!done || now - lastMs >= SKY_UPDATE_SECONDS * 1000)) {
      uint32_t t0 = millis();
      time_t utcNow = time(nullptr);
      bool ok = positions.update(utcNow, OBSERVER_LATITUDE, OBSERVER_LONGITUDE, OBSERVER_HEIGHT_METRES);
      SkySnapshot snap;
      snap.valid = ok;
      snap.starsValid = SkyPositions::starMatrix(utcNow, OBSERVER_LATITUDE, OBSERVER_LONGITUDE,
                                                 OBSERVER_HEIGHT_METRES, snap.starMatrix);
      snap.sunValid = SkyPositions::sunTeme(utcNow, snap.sunTeme);
      static uint32_t generation = 0;
      snap.generation = ++generation;
      snap.computedMs = millis();
      for (int i = 0; i < face::SKY_BODIES; i++) {
        snap.az[i] = float(positions.bodies[i].azimuth);
        snap.alt[i] = float(positions.bodies[i].altitude);
      }
      portENTER_CRITICAL(&skyLock);
      skyShared = snap;
      portEXIT_CRITICAL(&skyLock);
      if (!done || debugOutput)
        Serial.printf("Sky positions %s in %lu ms (Sun az %.1f alt %.1f)\n", ok ? "updated" : "FAILED",
                      (unsigned long)(snap.computedMs - t0), snap.az[0], snap.alt[0]);
      lastMs = now;
      done = true;
    }
    vTaskDelay(pdMS_TO_TICKS(250));
  }
}

// ---- Input ----------------------------------------------------------------

// The touch and knob tasks put events on a queue; loop() acts on them, so all
// screen and stopwatch changes happen in one place.
//
// Touch runs in its own task every 10 ms so drawing never delays it; only
// this task uses I2C after setup(). A stroke that travels SWIPE_MIN_PIXELS is
// a swipe, sent as soon as it gets that far. A short stroke that barely moves
// is a tap, sent when the finger lifts; it carries the time the finger went
// down, so the stopwatch starts and stops on the touch, not the release. The
// touch chip can report "no point" for a moment while a finger is still down,
// so a stroke only ends after TOUCH_RELEASE_MS with no contact at all.
constexpr int SWIPE_MIN_PIXELS = 50;
constexpr int TAP_MAX_PIXELS = 16;
constexpr uint32_t TAP_MAX_MS = 600;
constexpr uint32_t TOUCH_RELEASE_MS = 120;

QueueHandle_t inputQueue;  // Of InputEvent (InputEvent.h).

// Sky screen: the touch task adds finger movement here instead of sending
// swipes, and loop() takes it all at once each pass, so a fast drag never
// overflows the queue.
volatile bool dragMode = false;  // Set by loop(): true on the sky screen.

// Haptic effect for the touch task to play (it owns the I2C bus); 0 = none.
volatile uint8_t hapticRequest = 0;
int dragDx = 0, dragDy = 0;
portMUX_TYPE dragLock = portMUX_INITIALIZER_UNLOCKED;

void addDrag(int dx, int dy) {
  portENTER_CRITICAL(&dragLock);
  dragDx += dx;
  dragDy += dy;
  portEXIT_CRITICAL(&dragLock);
}

void sendInput(const InputEvent& e) { xQueueSend(inputQueue, &e, 0); }  // Drop if full.

// Touch position in screen pixels, using the orientation settings.
void orientTouch(uint16_t& x, uint16_t& y) {
  if (TOUCH_SWAP_XY) { uint16_t t = x; x = y; y = t; }
  if (TOUCH_FLIP_X) x = face::SIZE - 1 - x;
  if (TOUCH_FLIP_Y) y = face::SIZE - 1 - y;
}

face::Slide classifySwipe(int dx, int dy) {
  if (abs(dx) >= abs(dy)) return dx < 0 ? face::Slide::Left : face::Slide::Right;
  return dy < 0 ? face::Slide::Up : face::Slide::Down;
}

void touchTask(void*) {
  uint32_t lastContact = 0, downMs = 0;
  bool tracking = false, swiped = false;
  int startX = 0, startY = 0, lastX = 0, lastY = 0, samples = 0, travel2 = 0;
  bool dragging = false;
  int dragX = 0, dragY = 0;  // Last position passed on as drag movement.
  for (;;) {
    uint32_t now = millis();
    uint16_t x = 0, y = 0;
    if (board::readTouch(&x, &y)) {
      orientTouch(x, y);
      lastContact = now;
      if (!tracking) {
        tracking = true; swiped = false; dragging = false;
        startX = x; startY = y; samples = 0; travel2 = 0; downMs = now;
      }
      samples++;
      int dx = int(x) - startX, dy = int(y) - startY;
      if (dx * dx + dy * dy > travel2) travel2 = dx * dx + dy * dy;
      if (dragMode) {
        // Sky: once the finger moves more than a tap would, every movement
        // drags the sky. No swipes there: the MENU button leaves.
        if (!dragging && travel2 > TAP_MAX_PIXELS * TAP_MAX_PIXELS) {
          dragging = swiped = true;
          dragX = startX; dragY = startY;
        }
        if (dragging && (int(x) != dragX || int(y) != dragY)) {
          addDrag(int(x) - dragX, int(y) - dragY);
          dragX = x; dragY = y;
        }
      } else if (!swiped && travel2 >= SWIPE_MIN_PIXELS * SWIPE_MIN_PIXELS) {
        // Swipe as soon as the finger has travelled far enough; once per stroke.
        swiped = true;
        InputEvent e{EventType::Swipe, classifySwipe(dx, dy), 0, 0, 0, now};
        sendInput(e);
      }
      lastX = x; lastY = y;
    } else if (tracking && now - lastContact >= TOUCH_RELEASE_MS) {
      tracking = false;
      bool tap = !swiped && travel2 <= TAP_MAX_PIXELS * TAP_MAX_PIXELS && lastContact - downMs <= TAP_MAX_MS;
      if (tap) {
        InputEvent e{EventType::Tap, face::Slide::Left, int16_t(startX), int16_t(startY), 0, downMs};
        sendInput(e);
      }
      if (debugOutput)
        Serial.printf("Touch stroke: %d samples, (%d,%d) to (%d,%d), travel %d px, %lu ms, %s\n", samples,
                      startX, startY, lastX, lastY, int(sqrtf(float(travel2))),
                      (unsigned long)(lastContact - downMs),
                      dragging ? "DRAG" : (swiped ? "SWIPE" : (tap ? "TAP" : "ignored")));
    }
    uint8_t effect = hapticRequest;
    if (effect) {
      hapticRequest = 0;
      board::playHaptic(effect);
    }
    vTaskDelay(pdMS_TO_TICKS(10));
  }
}

// The knob's clicks are short pulses, so it is polled every few ms.
void knobTask(void*) {
  for (;;) {
    int step = board::pollKnob();
    if (step) {
      if (KNOB_REVERSE) step = -step;
      InputEvent e{EventType::Knob, face::Slide::Left, 0, 0, int8_t(step), millis()};
      sendInput(e);
    }
    vTaskDelay(pdMS_TO_TICKS(board::KNOB_POLL_MS));
  }
}

void serialCommands() {
  static char buffer[48];
  static size_t used = 0;
  static bool overflow = false;
  while (Serial.available()) {
    char c = Serial.read();
    if (c == '\r') continue;
    if (c != '\n') {
      if (used < sizeof buffer - 1) buffer[used++] = c; else overflow = true;
      continue;
    }
    buffer[used] = 0;
    if (!overflow && buffer[0] == 'T' && buffer[1] == ' ') {
      char* end = nullptr;
      long long epoch = strtoll(buffer + 2, &end, 10);
      if (end != buffer + 2 && *end == 0 && epoch >= 1577836800LL && epoch < 4102444800LL) {
        timeval tv{};
        tv.tv_sec = epoch;
        if (settimeofday(&tv, nullptr) == 0) {
          clockReady = true;
          if (!wifiActive) source = face::Source::Usb;
          Serial.println("TIME OK: USB UTC set");
          showNotice("USB TIME SET");
        }
      } else {
        Serial.println("Invalid UTC: use T followed by Unix seconds (2020-2099).");
      }
    } else if (!overflow && strcmp(buffer, "S") == 0) {
      startSync();
    } else if (!overflow && strcmp(buffer, "U") == 0) {
      showUtc = !showUtc;
    } else if (!overflow && buffer[1] == 0 && strchr("FRMB", buffer[0]) && buffer[0]) {
      // Same as a swipe: F = left, R = right, M = up (menu), B = down (back).
      face::Slide dir = buffer[0] == 'F' ? face::Slide::Left
                      : buffer[0] == 'R' ? face::Slide::Right
                      : buffer[0] == 'M' ? face::Slide::Up : face::Slide::Down;
      InputEvent e{EventType::Swipe, dir, 0, 0, 0, millis()};
      sendInput(e);
    } else if (!overflow && buffer[0] == 'G' && buffer[1] == ' ') {
      int dx = 0, dy = 0;  // Same as dragging a finger by dx dy (sky screen only).
      if (sscanf(buffer + 2, "%d %d", &dx, &dy) == 2 && abs(dx) <= 360 && abs(dy) <= 360) {
        if (dragMode) addDrag(dx, dy);
        else Serial.println("Drag ignored: only on the sky and Starlink screens.");
      } else {
        Serial.println("Invalid drag: use G dx dy (-360 to 360).");
      }
    } else if (!overflow && buffer[0] == 'K' && buffer[1] == ' ') {
      int step = atoi(buffer + 2);  // Same as knob clicks: K 1, K -3 ...
      if (step >= -20 && step <= 20 && step != 0) {
        InputEvent e{EventType::Knob, face::Slide::Left, 0, 0, int8_t(step), millis()};
        sendInput(e);
      } else {
        Serial.println("Invalid knob: use K followed by -20 to 20.");
      }
    } else if (!overflow && buffer[0] == 'P' && buffer[1] == ' ') {
      int x = -1, y = -1;  // Same as a tap at x y.
      if (sscanf(buffer + 2, "%d %d", &x, &y) == 2 && x >= 0 && y >= 0 && x < face::SIZE && y < face::SIZE) {
        InputEvent e{EventType::Tap, face::Slide::Left, int16_t(x), int16_t(y), 0, millis()};
        sendInput(e);
      } else {
        Serial.println("Invalid tap: use P x y (0-359).");
      }
    } else if (!overflow && strcmp(buffer, "L") == 0) {
      // Download Starlink orbits now. Sparingly: CelesTrak blocks addresses
      // that download more often than every 2 hours.
      satDownloadNow = true;
      Serial.println(wifiConfigured() ? "Starlink download requested." : "No Wi-Fi configured: cannot download.");
    } else if (!overflow && strcmp(buffer, "D") == 0) {
      debugOutput = !debugOutput;
      Serial.println(debugOutput ? "Debug reports on" : "Debug reports off");
    }
    used = 0;
    overflow = false;
  }
}

void pollButton() {
  static bool pressed = false;
  static uint32_t pressTime = 0;
  bool button = digitalRead(board::BOOT_BUTTON) == LOW;
  if (button && !pressed) pressTime = millis();
  if (!button && pressed) {
    uint32_t held = millis() - pressTime;
    if (held >= 1200) {
      if (!wifiConfigured()) showNotice("NO WIFI CONFIGURED");
      else if (wifiActive) showNotice("SYNC IN PROGRESS");
      else { startSync(); showNotice("NTP SYNC REQUESTED"); }
    } else if (held > 30) {
      showUtc = !showUtc;
    }
  }
  pressed = button;
}

// ---- Rendering --------------------------------------------------------------

void buildState(face::State& s) {
  timeval tv{};
  gettimeofday(&tv, nullptr);
  time_t now = tv.tv_sec;
  s.timeValid = clockReady;
  s.utc = showUtc;
  s.animMs = millis();
  s.milliseconds = int(tv.tv_usec / 1000);
  s.view = view;
  s.source = source;
  s.menuCurrent = currentApp;
  uint32_t ms = millis();
  s.swElapsedMs = stopwatchState.elapsed(ms);
  s.swLapMs = stopwatchState.currentLap(ms);
  s.swLastLapMs = stopwatchState.lastLapMs;
  s.swLapCount = stopwatchState.lapCount;
  s.swRunning = stopwatchState.running;
  const Aim& a = view == face::View::Sats ? satAim : skyAim;
  s.skyAz = a.az;
  s.skyAlt = a.alt;
  s.skyFov = a.fov;
  s.skyStars = a.stars;
  SkySnapshot snap;
  portENTER_CRITICAL(&skyLock);
  snap = skyShared;
  portEXIT_CRITICAL(&skyLock);
  s.skyValid = clockReady && snap.valid && ms - snap.computedMs < SKY_STALE_MS;
  memcpy(s.skyBodyAz, snap.az, sizeof snap.az);
  memcpy(s.skyBodyAlt, snap.alt, sizeof snap.alt);
  s.skyStarsValid = clockReady && snap.starsValid;
  memcpy(s.skyMatrix, snap.starMatrix, sizeof snap.starMatrix);
  s.skyGeneration = snap.generation;
  s.satStore = &satservice::store;
  s.satUtc = double(tv.tv_sec) + tv.tv_usec * 1e-6;
  s.satSunValid = clockReady && snap.sunValid;
  memcpy(s.satSun, snap.sunTeme, sizeof s.satSun);
  s.satSelected = satTracked;
  s.satSelectedIndex = satTrackedIndex;
  satservice::status(s.satStatus, sizeof s.satStatus);
  s.obsLat = OBSERVER_LATITUDE;
  s.obsLon = OBSERVER_LONGITUDE;
  s.obsHeight = OBSERVER_HEIGHT_METRES;
  s.factIndex = factIndex;
  // Tracking a satellite: the view follows it.
  sat::Look tracked;
  int index = -1;
  if (view == face::View::Sats && satTracked && s.skyValid && face::satSelectedLook(s, tracked, &index)) {
    satTrackedIndex = s.satSelectedIndex = index;
    float alt = asinf(fmaxf(-1, fminf(1, tracked.u))) / sky::DEG;
    if (fabsf(alt) < 89) satAim.az = sky::wrapAzimuth(atan2f(tracked.e, tracked.n) / sky::DEG);
    satAim.alt = alt;
    s.skyAz = satAim.az;
    s.skyAlt = satAim.alt;
  }
  s.tmLeftMs = countdownState.remaining(ms);
  s.tmSetMs = countdownState.setMs;
  s.tmRunning = countdownState.running;
  s.tmFinished = countdownState.finished;
  s.tmPaused = countdownState.paused();
  s.tmField = timerField;
  if (s.timeValid) {
    if (showUtc) {
      gmtime_r(&now, &s.t);
      strcpy(s.zone, "UTC");
    } else {
      localtime_r(&now, &s.t);
      strftime(s.zone, sizeof s.zone, "%Z", &s.t);
    }
  }
  long age = everSynced ? long(now - lastSyncEpoch) : 0;
  s.link = chrono_util::linkState(wifiConfigured(), wifiActive, everSynced, age, STALE_AFTER_SECONDS);

  if (notice[0] && int32_t(noticeUntil - millis()) > 0) {
    strcpy(s.status, notice);
    s.statusColour = lcars::PEACH;
  } else if (wifiActive && ntpPending) {
    strcpy(s.status, "WIFI TIME SYNC");
    s.statusColour = lcars::ORANGE;
  } else if (wifiActive) {
    strcpy(s.status, "WIFI STARLINK DATA");
    s.statusColour = lcars::ORANGE;
  } else if (!clockReady) {
    strcpy(s.status, wifiConfigured() ? "NTP SYNC FAILED - RETRYING" : "SET TIME VIA USB");
    s.statusColour = lcars::RED;
  } else if (s.link == chrono_util::Link::Synced) {
    tm synced{};
    if (showUtc) gmtime_r(&lastSyncEpoch, &synced); else localtime_r(&lastSyncEpoch, &synced);
    snprintf(s.status, sizeof s.status, "NTP SYNC %02d:%02d", synced.tm_hour, synced.tm_min);
  } else if (source == face::Source::Usb) {
    strcpy(s.status, "USB TIME SET");
  } else {
    strcpy(s.status, "NTP SYNC OVERDUE");
    s.statusColour = lcars::RED;
  }
}

const char* viewName(face::View v) {
  switch (v) {
    case face::View::Digital: return "digital";
    case face::View::Analogue: return "analogue";
    case face::View::Menu: return "menu";
    case face::View::Stopwatch: return "stopwatch";
    case face::View::Sky: return "sky";
    case face::View::Timer: return "timer";
    case face::View::Sats: return "starlink";
    case face::View::Facts: return "facts";
  }
  return "?";
}

void render() {
  face::State s;
  buildState(s);
  // Frame timing for the "D" debug report. Sending overlaps the next draw.
  static uint32_t frames = 0, drawTotal = 0, drawMax = 0, sendTotal = 0, reportAt = 0;
  uint16_t* px = backBuffer();
  uint32_t t0 = micros();
  renderer.draw(px, s);
  uint32_t drawn = micros() - t0;
  if (skyLike(view)) reportSkyProfile();
  showBackBuffer();
  frames++;
  drawTotal += drawn;
  sendTotal += lastSendUs;
  if (drawn > drawMax) drawMax = drawn;
  if (int32_t(millis() - reportAt) >= 2000) {
    if (debugOutput && frames)
      Serial.printf("Frames (%s): draw avg %lu us, max %lu us; send avg %lu us; %lu frames\n",
                    viewName(view), (unsigned long)(drawTotal / frames),
                    (unsigned long)drawMax, (unsigned long)(sendTotal / frames), (unsigned long)frames);
    frames = drawTotal = drawMax = sendTotal = 0;
    reportAt = millis();
  }
}

// Slide from the screen showing now to another one. Both pictures are made
// first; each animation frame is then only two row copies, so the slide runs
// as fast as the panel accepts frames. Time stands still for the ~0.3 s slide.
void showScreen(face::View next, face::Slide dir) {
  uint32_t started = millis();
  memcpy(slideFrom, frameBuffer[shownIndex], FRAME_BYTES);  // What is on screen now.
  view = next;
  face::State s;
  buildState(s);
  renderer.draw(slideTo, s);
  uint32_t prepared = millis();
  int frames = 0;
  for (;;) {
    float t = float(millis() - prepared) / SLIDE_MS;
    int offset = int(lroundf(face::SIZE * face::slideEase(t)));
    face::composeSlide(backBuffer(), slideFrom, slideTo, dir, offset);
    showBackBuffer();
    frames++;
    if (offset >= face::SIZE) break;
  }
  Serial.printf("Screen: %s\n", viewName(view));
  if (debugOutput)
    Serial.printf("Slide: prepared in %lu ms, %d frames in %lu ms\n",
                  (unsigned long)(prepared - started), frames, (unsigned long)(millis() - prepared));
}

// ---- Navigation and controls --------------------------------------------------
//
//   any app  --swipe up-->   menu (slides up from the bottom)
//   menu     --tap an app--> that app (menu slides away downwards)
//   menu     --swipe down--> back to the app you came from
//   clock    --swipe left or right--> the other face
//   sky      drag: move the sky; tap: centre there (or on the body, named star
//            or deep-sky object tapped);
//            knob: zoom; AZ/ALT pill: whole sky; STARS: stars on or off;
//            MENU: back to the menu (swipes drag the sky, so they cannot)
//   timer    tap HRS/MIN/SEC, turn the knob to set it; START/PAUSE/RESUME,
//            RESET; when the time is up it flashes and buzzes, tap to stop
//   starlink as the sky, and tap a satellite to track it (the view follows
//            it); a drag, or a tap elsewhere, stops tracking
//   facts    opens on a random fact; NEXT: another; MENU: back to the menu

// A random fact, never the one showing.
void pickFact() {
  factIndex = (factIndex + 1 + int(esp_random() % uint32_t(facts::COUNT - 1))) % facts::COUNT;
  Serial.printf("Fact %d of %d\n", factIndex + 1, facts::COUNT);
}

void openApp(int app) {
  currentApp = app;
  if (app == face::MENU_FACTS) pickFact();
  showScreen(appView(app), face::Slide::Down);
}

bool redrawNow = false;  // Draw on the next pass of loop(), not at the next frame time.

// After the sky view changes: show it at once and report it.
void skyChanged(bool report = true) {
  redrawNow = true;
  const Aim& a = aim();
  if (report)
    Serial.printf("%s: az %.1f alt %.1f fov %.1f, stars %s\n", view == face::View::Sats ? "Starlink" : "Sky", a.az,
                  a.alt, a.fov, a.stars ? "on" : "off");
}

// Debug report of the last sky layer rebuild, split into its stages.
void reportSkyProfile() {
  static uint32_t lastTotal = 0;
  uint32_t* p = face::skyProfileUs;
  uint32_t total = p[0] + p[1] + p[2] + p[3];
  if (!debugOutput || total == lastTotal) return;
  lastTotal = total;
  Serial.printf("Sky layer: grid %lu us, pixels %lu us, compass %lu us, readouts %lu us\n", (unsigned long)p[0],
                (unsigned long)p[1], (unsigned long)p[2], (unsigned long)p[3]);
}

void handleSwipe(face::Slide dir) {
  if (view == face::View::Menu) {
    if (dir == face::Slide::Down) openApp(currentApp);
    return;
  }
  if (skyLike(view)) return;  // Swipes drag the sky there (see touchTask).
  if (dir == face::Slide::Up) {
    showScreen(face::View::Menu, face::Slide::Up);
  } else if ((dir == face::Slide::Left || dir == face::Slide::Right) &&
             (view == face::View::Digital || view == face::View::Analogue)) {
    analogueFace = !analogueFace;
    showScreen(clockView(), dir);
    settings.putBool("analogue", analogueFace);  // After the animation: flash writes take time.
  }
}

void handleTap(int x, int y, uint32_t ms) {
  if (view == face::View::Menu) {
    int item = face::menuItemAt(x, y);
    if (item >= 0) openApp(item);
  } else if (view == face::View::Stopwatch) {
    int button = face::stopwatchButtonAt(x, y);
    if (button == face::SW_START_STOP) {
      stopwatchState.startStop(ms);
      Serial.println(stopwatchState.running ? "Stopwatch: start" : "Stopwatch: stop");
    } else if (button == face::SW_LAP_RESET) {
      bool wasRunning = stopwatchState.running;
      stopwatchState.lapOrReset(ms);
      Serial.println(wasRunning ? "Stopwatch: lap" : "Stopwatch: reset");
    }
  } else if (view == face::View::Timer) {
    if (countdownState.finished) {  // Any tap stops the alarm.
      countdownState.reset();
      Serial.println("Timer: alarm stopped");
      return;
    }
    int field = face::timerFieldAt(x, y);
    int button = face::stopwatchButtonAt(x, y);
    if (field >= 0 && !countdownState.running) {
      timerField = field;
    } else if (button == face::SW_START_STOP) {
      countdownState.startPause(ms);
      Serial.println(countdownState.running ? "Timer: start" : "Timer: pause");
    } else if (button == face::SW_LAP_RESET) {
      countdownState.reset();
      Serial.println("Timer: reset");
    }
  } else if (view == face::View::Facts) {
    int button = face::factButtonAt(x, y);
    if (button == face::FACT_NEXT) {
      pickFact();
      redrawNow = true;
    } else if (button == face::FACT_MENU) {
      showScreen(face::View::Menu, face::Slide::Up);
    }
  } else if (skyLike(view)) {
    const bool sats = view == face::View::Sats;
    Aim& a = aim();
    int button = face::skyButtonAt(x, y);
    if (button == face::SKY_MENU) {
      showScreen(face::View::Menu, face::Slide::Up);
      return;
    }
    if (button == face::SKY_RESET) {  // Back to the whole sky.
      a.az = 180; a.alt = 90; a.fov = sky::FOV_MAX;
      if (sats) satTracked = 0;
      skyChanged();
      return;
    }
    if (button == face::SKY_STARS) {
      a.stars = !a.stars;
      skyChanged();
      return;
    }
    // Starlink: track the satellite tapped. Otherwise centre on the body
    // tapped, else a named star or deep-sky object near the tap, else the
    // point tapped.
    face::State s;
    buildState(s);
    float az, alt;
    const char* object = nullptr;
    int index = -1;
    uint32_t picked = sats ? face::satAt(s, x, y, &index) : 0;
    if (sats) satTracked = 0;
    int body = face::skyBodyAt(s, x, y);
    if (picked) {
      satTracked = picked;
      satTrackedIndex = index;
      Serial.printf("Starlink: tracking %.*s\n", sat::NAME_LEN, satservice::store.names[index]);
    } else if (body >= 0) {
      a.az = s.skyBodyAz[body];
      a.alt = s.skyBodyAlt[body];
      Serial.printf("Sky: centred on %s\n", face::SKY_NAMES[body]);
    } else if ((object = face::skyObjectAt(s, x, y, az, alt)) != nullptr) {
      if (fabsf(alt) < 89) a.az = az;
      a.alt = alt;
      Serial.printf("Sky: centred on %s\n", object);
    } else if (face::length(x + 0.5f - face::CENTER, y + 0.5f - face::CENTER) > 10 &&
               face::skyPointAt(s, x, y, az, alt)) {
      // Near straight up or down, keep the azimuth so the picture does not spin.
      if (fabsf(alt) < 89) a.az = az;
      a.alt = alt;
    } else {
      return;
    }
    skyChanged();
  }
}

// The knob never changes screens. On the sky screen it zooms; elsewhere it is
// free for a future use. step is +1 for a click one way and -1 for the other
// (see KNOB_REVERSE); +1 zooms in.
void onKnobTurn(int step) {
  if (skyLike(view)) {
    aim().fov = sky::zoom(aim().fov, step);
    skyChanged();
  } else if (view == face::View::Timer && !countdownState.running && !countdownState.finished) {
    countdownState.adjust(timerField, step);
    redrawNow = true;
    char buf[16];
    countdown::format(buf, sizeof buf, countdownState.setMs);
    Serial.printf("Timer set: %s\n", buf);
  }
}

// When the countdown reaches zero: show the timer screen, flash and buzz
// until a tap (the buzzing stops by itself after ALARM_BUZZ_FOR_MS).
void pollCountdown() {
  uint32_t now = millis();
  if (countdownState.update(now)) {
    Serial.println("Timer: time up");
    alarmStartedMs = now;
    nextBuzzMs = now;
    if (view != face::View::Timer) {
      currentApp = face::MENU_TIMER;
      showScreen(face::View::Timer, face::Slide::Down);
      xQueueReset(inputQueue);
    }
  }
  if (countdownState.finished && now - alarmStartedMs < ALARM_BUZZ_FOR_MS && chrono_util::reached(now, nextBuzzMs)) {
    hapticRequest = 16;  // One-second alert.
    nextBuzzMs = now + ALARM_BUZZ_EVERY_MS;
  }
}

// Sky screen: apply the finger movement gathered since the last pass.
void applyDrag() {
  portENTER_CRITICAL(&dragLock);
  int dx = dragDx, dy = dragDy;
  dragDx = dragDy = 0;
  portEXIT_CRITICAL(&dragLock);
  if ((dx || dy) && skyLike(view)) {
    if (view == face::View::Sats && satTracked) {
      satTracked = 0;  // Dragging takes over from tracking.
      Serial.println("Starlink: tracking stopped");
    }
    Aim& a = aim();
    sky::pan(a.az, a.alt, a.fov, float(dx), float(dy), face::SKY_R);
    skyChanged(debugOutput);
  }
}

void handleInput() {
  dragMode = skyLike(view);
  applyDrag();
  InputEvent e;
  while (xQueueReceive(inputQueue, &e, 0) == pdTRUE) {
    switch (e.type) {
      case EventType::Swipe:
        handleSwipe(e.direction);
        xQueueReset(inputQueue);  // Drop touches that arrived during a slide.
        return;
      case EventType::Tap: {
        if (debugOutput) Serial.printf("Tap at (%d,%d) on %s\n", e.x, e.y, viewName(view));
        face::View before = view;
        handleTap(e.x, e.y, e.ms);
        if (view != before) {
          xQueueReset(inputQueue);  // Screen changed: drop touches from during the slide.
          return;
        }
        break;
      }
      case EventType::Knob:
        if (debugOutput) Serial.printf("Knob: %+d\n", e.step);
        onKnobTurn(e.step);
        break;
    }
  }
}

void halt(const char* why) {
  Serial.println(why);
  while (true) delay(1000);
}

void setup() {
  pinMode(board::BOOT_BUTTON, INPUT_PULLUP);
  Serial.begin(115200);

  // Local time rules apply to USB-set time too, not only after NTP.
  setenv("TZ", TIMEZONE, 1);
  tzset();

  stripDone = xSemaphoreCreateBinary();
  bufferFree[0] = xSemaphoreCreateBinary();
  bufferFree[1] = xSemaphoreCreateBinary();
  sendQueue = xQueueCreate(1, sizeof(int));
  if (!stripDone || !bufferFree[0] || !bufferFree[1] || !sendQueue) halt("Out of memory (RTOS objects)");
  xSemaphoreGive(bufferFree[0]);
  xSemaphoreGive(bufferFree[1]);
  inputQueue = xQueueCreate(8, sizeof(InputEvent));
  if (!inputQueue) halt("Out of memory (input queue)");
  settings.begin("lcars-clock", false);
  analogueFace = settings.getBool("analogue", false);
  view = clockView();

  auto psram = [](size_t n) { return heap_caps_aligned_alloc(64, n, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT); };
  frameBuffer[0] = static_cast<uint16_t*>(psram(FRAME_BYTES));
  frameBuffer[1] = static_cast<uint16_t*>(psram(FRAME_BYTES));
  slideFrom = static_cast<uint16_t*>(psram(FRAME_BYTES));
  slideTo = static_cast<uint16_t*>(psram(FRAME_BYTES));
  for (auto& strip : stripBuffer)
    strip = static_cast<uint16_t*>(heap_caps_malloc(STRIP_BYTES, MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL));
  if (!frameBuffer[0] || !frameBuffer[1] || !slideFrom || !slideTo || !stripBuffer[0] || !stripBuffer[1] ||
      !renderer.begin(psram))
    halt("Memory allocation failed");
  memset(frameBuffer[0], 0, FRAME_BYTES);
  memset(frameBuffer[1], 0, FRAME_BYTES);

  // Set the display up from core 0, where the display task runs, so the SPI
  // interrupt is on the same core as the task that queues transfers. With
  // the two on different cores the SPI driver can hang now and then.
  static volatile int displayOk = -1;
  xTaskCreatePinnedToCore([](void*) {
    displayOk = board::initDisplay(stripSent, nullptr, &panel) ? 1 : 0;
    vTaskDelete(nullptr);
  }, "lcdinit", 4096, nullptr, 3, nullptr, 0);
  while (displayOk < 0) delay(1);
  if (!displayOk) halt("Display init failed");
  board::initBacklight(BACKLIGHT_PERCENT);
  if (!board::initTouch()) Serial.println("Touch controller not answering; swipes may not work.");
  if (!board::initHaptics()) Serial.println("Haptic driver not answering; the timer alarm will not buzz.");
  board::initKnob();

  face::panelByteSwap = true;  // Draw in the panel's byte order.
  face::profileClock = [] { return uint32_t(micros()); };
  face::cacheAlloc = [](size_t n) { return heap_caps_malloc(n, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT); };
  // Build every screen's static layer now, so the first switch does not wait.
  for (int v = 0; v < face::VIEW_COUNT; v++) {
    face::State warm;
    buildState(warm);
    warm.view = face::View(v);
    renderer.draw(slideTo, warm);
  }
  xTaskCreatePinnedToCore(displayTask, "display", 4096, nullptr, 3, nullptr, 0);
  xTaskCreate(touchTask, "touch", 4096, nullptr, 2, nullptr);
  xTaskCreate(knobTask, "knob", 2048, nullptr, 2, nullptr);
  // Stack in PSRAM: this task never writes flash, and the internal RAM is
  // needed for the TLS download of Starlink orbits.
  xTaskCreatePinnedToCoreWithCaps(skyTask, "sky", 16384, nullptr, 1, nullptr, 0, MALLOC_CAP_SPIRAM);
  xTaskCreatePinnedToCore(satservice::task, "sats", 16384, nullptr, 1, nullptr, 0);

  // If loop() ever stalls for 5 s, reset (and print where it was stuck).
  enableLoopWDT();
  Serial.printf("Internal RAM: %u bytes free, largest block %u\n",
                unsigned(heap_caps_get_free_size(MALLOC_CAP_INTERNAL)),
                unsigned(heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL)));
  if (wifiConfigured()) startSync();
  else Serial.println("Wi-Fi not configured. Set time with set-time.ps1.");
  Serial.println("Commands (newline): T <Unix seconds> = set UTC, S = sync now, U = toggle UTC/local, "
                 "F/R/M/B = swipe left/right/up/down, P x y = tap, K n = knob clicks, G dx dy = drag, "
                 "L = download Starlink orbits now, D = touch/knob/frame debug reports.");
}

void loop() {
  static uint32_t lastFrame = 0;
  serialCommands();
  pollButton();
  handleInput();
  pollSync();
  pollCountdown();
  bool moving = view == face::View::Analogue || (view == face::View::Stopwatch && stopwatchState.running);
  uint32_t interval = view == face::View::Sats ? SATS_FRAME_MS : (moving ? MOVING_FRAME_MS : STILL_FRAME_MS);
  if (redrawNow || millis() - lastFrame >= interval) {
    lastFrame = millis();
    redrawNow = false;
    render();
  }
  delay(1);
}
