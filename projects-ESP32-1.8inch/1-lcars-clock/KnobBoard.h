#pragma once
#include <stdint.h>
#include <esp_lcd_panel_io.h>
#include <esp_lcd_panel_ops.h>

// Hardware for the Waveshare ESP32-S3-Knob-Touch-LCD-1.8 (ESP32-S3 side).
// Pins come from Waveshare's demo code (lcd_config.h, 04_Encoder_Test).
namespace board {

constexpr int WIDTH = 360, HEIGHT = 360;

// Display: SH8601-compatible panel on QSPI.
constexpr int LCD_CS = 14, LCD_PCLK = 13, LCD_D0 = 15, LCD_D1 = 16, LCD_D2 = 17, LCD_D3 = 18;
constexpr int LCD_RST = 21, LCD_BACKLIGHT = 47;

// Touch: CST816 on I2C.
constexpr int TOUCH_SDA = 11, TOUCH_SCL = 12;
constexpr uint8_t TOUCH_ADDR = 0x15;

// Knob: two switch lines with pull-ups. Each click pulls one line low
// briefly: A for one direction, B for the other.
constexpr int KNOB_A = 8, KNOB_B = 7;

constexpr int BOOT_BUTTON = 0;

// Largest block sent to the panel in one go. The sketch sends a frame in
// strips of this many rows (must be even: the panel wants even coordinates).
constexpr int STRIP_ROWS = 24;

// Sets up the QSPI bus and the panel. done is called (from an interrupt)
// when each strip has finished sending.
bool initDisplay(esp_lcd_panel_io_color_trans_done_cb_t done, void* ctx, esp_lcd_panel_handle_t* panel);

void initBacklight(int percent);
void setBacklight(int percent);

bool initTouch();
// True while a finger is down; x, y in screen pixels.
bool readTouch(uint16_t* x, uint16_t* y);

// Haptic motor: DRV2605 on the same I2C bus as the touch chip (address 0x5A),
// driving a small vibration motor (ERM, open loop, as in Waveshare's demo).
// Call initHaptics() after initTouch(). Effects are from the DRV2605's
// built-in library 1, for example 1 = strong click, 14 = strong buzz,
// 16 = one-second alert. Use I2C from one task only.
constexpr uint8_t HAPTIC_ADDR = 0x5A;
bool initHaptics();
void playHaptic(uint8_t effect);

// Knob decoder, to be called every KNOB_POLL_MS. Returns +1 (line A click),
// -1 (line B click) or 0.
constexpr uint32_t KNOB_POLL_MS = 3;
void initKnob();
int pollKnob();

}  // namespace board
