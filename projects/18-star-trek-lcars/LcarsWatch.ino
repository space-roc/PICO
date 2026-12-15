#include <Arduino.h>
#include <esp_heap_caps.h>
#include <esp_lcd_panel_io.h>
#include <esp_lcd_panel_ops.h>
#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>
#include <freertos/semphr.h>
#include <Preferences.h>
#include <WiFi.h>
#include <Wire.h>
#include <esp_sntp.h>
#include <sys/time.h>
#include "Display_SPD2010.h"
#include "I2C_Driver.h"
#include "TCA9554PWR.h"
#include "Touch_SPD2010.h"
#include "WatchConfig.h"
#include "WatchFace.h"
#include "wifi_secrets.h"

// LCARS-style pocket watch for the Waveshare ESP32-S3-Touch-LCD-1.46B.
// Time comes from NTP over Wi-Fi (every RESYNC_HOURS) or from USB (set-time.ps1).
constexpr int BOOT_BUTTON_PIN = 0, POWER_BUTTON_PIN = 6, BATTERY_ENABLE_PIN = 7;
constexpr uint32_t DIGITAL_FRAME_MS = 100;
constexpr uint32_t ANALOGUE_FRAME_MS = 50;  // Smoother sweep for the second hand.
constexpr uint32_t SLIDE_MS = 320;          // Length of the swipe slide animation.
constexpr size_t FRAME_BYTES = size_t(face::SIZE) * face::SIZE * sizeof(uint16_t);

Preferences settings;  // Remembers the chosen face across power-offs.
bool analogueFace = false;

// Display pipeline: the main loop draws into one frame buffer while the
// display task sends the other to the panel, so drawing and sending overlap.
// Frames are drawn in the panel's byte order (face::panelByteSwap), so they
// go straight to esp_lcd without the vendor LCD_addWindow's CPU byte swap.
extern esp_lcd_panel_handle_t panel_handle;  // Defined in Display_SPD2010.cpp.
uint16_t* frameBuffer[2];
uint16_t *slideFrom, *slideTo;               // Snapshots for the slide.
SemaphoreHandle_t displayDone, bufferFree[2];
QueueHandle_t sendQueue;
int backIndex = 0, shownIndex = 0;
volatile uint32_t lastSendUs = 0;
face::Renderer renderer;  // Caches each face's static layer; see WatchFace.h.

volatile bool syncArrived = false;  // Set by the SNTP callback (another task).
bool clockReady = false, wifiActive = false, everSynced = false, showUtc = START_IN_UTC;
face::Source source = face::Source::None;
uint32_t wifiStartedMs = 0, nextSyncMs = 0;
time_t lastSyncEpoch = 0;
char notice[32] = "";
uint32_t noticeUntil = 0;

// Separate task keeps PWR usable whatever the main loop is doing.
void powerButtonTask(void*) {
  bool armed = false, holding = false;
  uint32_t started = 0;
  for (;;) {
    bool pressed = digitalRead(POWER_BUTTON_PIN) == LOW;
    if (!pressed) { armed = true; holding = false; }
    if (armed && pressed) {
      if (!holding) { holding = true; started = millis(); }
      if (millis() - started >= 2000) {
        digitalWrite(BATTERY_ENABLE_PIN, LOW);  // USB can still power the board.
        vTaskDelete(nullptr);
      }
    }
    vTaskDelay(pdMS_TO_TICKS(20));
  }
}

// build.ps1 wires this into the vendor driver. Never reuse the DMA buffer early.
bool lcarsDisplayDone(esp_lcd_panel_io_handle_t, esp_lcd_panel_io_event_data_t*, void*) {
  BaseType_t wake = pdFALSE;
  xSemaphoreGiveFromISR(displayDone, &wake);
  return wake == pdTRUE;
}

void displayTask(void*) {
  for (;;) {
    int index;
    if (xQueueReceive(sendQueue, &index, portMAX_DELAY) != pdTRUE) continue;
    uint32_t t0 = micros();
    esp_lcd_panel_draw_bitmap(panel_handle, 0, 0, face::SIZE, face::SIZE, frameBuffer[index]);
    if (xSemaphoreTake(displayDone, pdMS_TO_TICKS(1000)) != pdTRUE) {
      Serial.println("LCD transfer timeout; reset required.");
      for (;;) vTaskDelay(pdMS_TO_TICKS(1000));
    }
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
  Serial.println("Wi-Fi on: requesting NTP time.");
}

void stopWifi() {
  esp_sntp_stop();
  WiFi.disconnect(true);
  WiFi.mode(WIFI_OFF);
  wifiActive = false;
}

void pollSync() {
  uint32_t now = millis();
  if (wifiActive) {
    if (syncArrived) {
      stopWifi();
      clockReady = everSynced = true;
      source = face::Source::Ntp;
      lastSyncEpoch = time(nullptr);
      nextSyncMs = now + RESYNC_HOURS * 3600000UL;
      Serial.println("TIME OK: NTP synchronised; Wi-Fi off until next sync.");
      showNotice("NTP SYNC COMPLETE");
    } else if (now - wifiStartedMs > WIFI_TIMEOUT_SECONDS * 1000UL) {
      stopWifi();
      nextSyncMs = now + RETRY_MINUTES * 60000UL;
      Serial.println("Wi-Fi time unavailable; will retry. USB time still works (set-time.ps1).");
      showNotice("NTP SYNC FAILED");
    }
  } else if (wifiConfigured() && chrono_util::reached(now, nextSyncMs)) {
    startSync();
  }
}

// ---- Input ----------------------------------------------------------------

// A swipe in any direction switches face, and the faces slide the way the
// finger moved; taps are ignored.
//
// Touch runs in its own task every 10 ms so drawing never delays it. This is
// safe because after setup() nothing else uses I2C (the backlight is PWM).
// The SPD2010 often reports "no point" for a moment while a finger is still
// down, so a stroke only ends after TOUCH_RELEASE_MS with no contact at all.
constexpr int SWIPE_MIN_PIXELS = 60;
constexpr uint32_t TOUCH_RELEASE_MS = 250;
volatile bool faceToggleRequested = false;  // Set by the touch task, handled in loop().
volatile uint8_t swipeDirection = uint8_t(face::Slide::Left);
volatile bool debugOutput = false;          // Serial "D" toggles touch/frame reports.

face::Slide classifySwipe(int dx, int dy) {
  if (TOUCH_SWAP_XY) { int t = dx; dx = dy; dy = t; }
  if (TOUCH_FLIP_X) dx = -dx;
  if (TOUCH_FLIP_Y) dy = -dy;
  if (abs(dx) >= abs(dy)) return dx < 0 ? face::Slide::Left : face::Slide::Right;
  return dy < 0 ? face::Slide::Up : face::Slide::Down;
}

void touchTask(void*) {
  uint32_t lastContact = 0;
  bool tracking = false, swiped = false;
  int startX = 0, startY = 0, lastX = 0, lastY = 0, samples = 0, travel2 = 0;
  for (;;) {
    uint32_t now = millis();
    uint16_t x = 0, y = 0, strength = 0;
    uint8_t count = 0;
    bool down = Touch_Get_xy(&x, &y, &strength, &count, 1) && count > 0 &&
                x < face::SIZE && y < face::SIZE;
    if (down) {
      lastContact = now;
      if (!tracking) {
        tracking = true; swiped = false;
        startX = x; startY = y; samples = 0; travel2 = 0;
      }
      samples++;
      int dx = int(x) - startX, dy = int(y) - startY;
      if (dx * dx + dy * dy > travel2) travel2 = dx * dx + dy * dy;
      // Switch as soon as the finger has travelled far enough; once per stroke.
      if (!swiped && travel2 >= SWIPE_MIN_PIXELS * SWIPE_MIN_PIXELS) {
        swiped = true;
        swipeDirection = uint8_t(classifySwipe(dx, dy));
        faceToggleRequested = true;
      }
      lastX = x; lastY = y;
    } else if (tracking && now - lastContact >= TOUCH_RELEASE_MS) {
      tracking = false;
      if (debugOutput)
        Serial.printf("Touch stroke: %d samples, (%d,%d) to (%d,%d), travel %d px, %s\n", samples,
                      startX, startY, lastX, lastY, int(sqrtf(float(travel2))),
                      swiped ? "SWIPE" : "ignored");
    }
    vTaskDelay(pdMS_TO_TICKS(10));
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
    } else if (!overflow && strcmp(buffer, "F") == 0) {
      swipeDirection = uint8_t(face::Slide::Left);
      faceToggleRequested = true;  // Same slide as a swipe to the left.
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
  bool button = digitalRead(BOOT_BUTTON_PIN) == LOW;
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
  s.analogue = analogueFace;
  s.source = source;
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
  } else if (wifiActive) {
    strcpy(s.status, "WIFI TIME SYNC");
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

void render() {
  face::State s;
  buildState(s);
  // Frame timing for the "D" debug report. Sending overlaps the next draw.
  static uint32_t frames = 0, drawTotal = 0, drawMax = 0, sendTotal = 0, reportAt = 0;
  uint16_t* px = backBuffer();
  uint32_t t0 = micros();
  renderer.draw(px, s);
  uint32_t drawn = micros() - t0;
  showBackBuffer();
  frames++;
  drawTotal += drawn;
  sendTotal += lastSendUs;
  if (drawn > drawMax) drawMax = drawn;
  if (int32_t(millis() - reportAt) >= 2000) {
    if (debugOutput && frames)
      Serial.printf("Frames (%s): draw avg %lu us, max %lu us; send avg %lu us; %lu frames\n",
                    analogueFace ? "analogue" : "digital", (unsigned long)(drawTotal / frames),
                    (unsigned long)drawMax, (unsigned long)(sendTotal / frames), (unsigned long)frames);
    frames = drawTotal = drawMax = sendTotal = 0;
    reportAt = millis();
  }
}

// Slide from the face on screen to the other face. Both pictures are made
// first; each animation frame is then only two row copies, so the slide runs
// as fast as the panel accepts frames. Time stands still for the ~0.3 s slide.
void slideToOtherFace(face::Slide dir) {
  uint32_t started = millis();
  memcpy(slideFrom, frameBuffer[shownIndex], FRAME_BYTES);  // What is on screen now.
  analogueFace = !analogueFace;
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
  settings.putBool("analogue", analogueFace);  // After the animation: flash writes take time.
  Serial.println(analogueFace ? "Face: analogue" : "Face: digital");
  if (debugOutput)
    Serial.printf("Slide: prepared in %lu ms, %d frames in %lu ms\n",
                  (unsigned long)(prepared - started), frames, (unsigned long)(millis() - prepared));
}

void setup() {
  pinMode(BATTERY_ENABLE_PIN, OUTPUT);
  digitalWrite(BATTERY_ENABLE_PIN, HIGH);
  pinMode(POWER_BUTTON_PIN, INPUT);
  pinMode(BOOT_BUTTON_PIN, INPUT_PULLUP);
  Serial.begin(115200);
  xTaskCreate(powerButtonTask, "power-button", 2048, nullptr, 1, nullptr);

  // Local time rules apply to USB-set time too, not only after NTP.
  setenv("TZ", TIMEZONE, 1);
  tzset();

  displayDone = xSemaphoreCreateBinary();
  bufferFree[0] = xSemaphoreCreateBinary();
  bufferFree[1] = xSemaphoreCreateBinary();
  sendQueue = xQueueCreate(1, sizeof(int));
  if (!displayDone || !bufferFree[0] || !bufferFree[1] || !sendQueue) while (true) delay(1000);
  xSemaphoreGive(bufferFree[0]);
  xSemaphoreGive(bufferFree[1]);
  settings.begin("lcars-watch", false);
  analogueFace = settings.getBool("analogue", false);

  I2C_Init();
  Wire.setTimeOut(50);
  TCA9554PWR_Init(0);
  Backlight_Init();
  LCD_Init();
  Set_Backlight(BACKLIGHT_PERCENT);
  Touch_Init();
  auto psram = [](size_t n) { return heap_caps_malloc(n, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT); };
  frameBuffer[0] = static_cast<uint16_t*>(psram(FRAME_BYTES));
  frameBuffer[1] = static_cast<uint16_t*>(psram(FRAME_BYTES));
  slideFrom = static_cast<uint16_t*>(psram(FRAME_BYTES));
  slideTo = static_cast<uint16_t*>(psram(FRAME_BYTES));
  if (!frameBuffer[0] || !frameBuffer[1] || !slideFrom || !slideTo || !renderer.begin(psram)) {
    Serial.println("PSRAM allocation failed");
    while (true) delay(1000);
  }
  memset(frameBuffer[0], 0, FRAME_BYTES);
  memset(frameBuffer[1], 0, FRAME_BYTES);
  face::panelByteSwap = true;  // Draw in the panel's byte order.
  // Build both faces' static layers now, so the first swipe does not wait.
  {
    face::State warm;
    buildState(warm);
    warm.analogue = !analogueFace;
    renderer.draw(slideTo, warm);
  }
  xTaskCreatePinnedToCore(displayTask, "display", 4096, nullptr, 3, nullptr, 0);
  // From here on only the touch task uses I2C.
  xTaskCreate(touchTask, "touch", 4096, nullptr, 2, nullptr);

  if (wifiConfigured()) startSync();
  else Serial.println("Wi-Fi not configured. Set time with set-time.ps1.");
  Serial.println("Commands (newline): T <Unix seconds> = set UTC, S = sync now, U = toggle UTC/local, "
                 "F = switch face, D = touch/frame debug reports.");
}

void loop() {
  static uint32_t lastFrame = 0;
  serialCommands();
  pollButton();
  if (faceToggleRequested) {
    faceToggleRequested = false;
    slideToOtherFace(face::Slide(swipeDirection));
  }
  pollSync();
  if (millis() - lastFrame >= (analogueFace ? ANALOGUE_FRAME_MS : DIGITAL_FRAME_MS)) {
    lastFrame = millis();
    render();
  }
  delay(1);
}
