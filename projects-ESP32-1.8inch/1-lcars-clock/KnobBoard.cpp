#include "KnobBoard.h"
#include <Arduino.h>
#include <Wire.h>
#include <driver/spi_master.h>
#include "esp_lcd_sh8601.h"

extern "C" const sh8601_lcd_init_cmd_t* knob_panel_init_cmds(uint16_t* count);

namespace board {

bool initDisplay(esp_lcd_panel_io_color_trans_done_cb_t done, void* ctx, esp_lcd_panel_handle_t* panel) {
  spi_bus_config_t bus = {};
  bus.sclk_io_num = LCD_PCLK;
  bus.data0_io_num = LCD_D0;
  bus.data1_io_num = LCD_D1;
  bus.data2_io_num = LCD_D2;
  bus.data3_io_num = LCD_D3;
  bus.data4_io_num = bus.data5_io_num = bus.data6_io_num = bus.data7_io_num = -1;
  bus.max_transfer_sz = WIDTH * STRIP_ROWS * 2;
  if (spi_bus_initialize(SPI2_HOST, &bus, SPI_DMA_CH_AUTO) != ESP_OK) return false;

  esp_lcd_panel_io_spi_config_t io = {};
  io.cs_gpio_num = LCD_CS;
  io.dc_gpio_num = -1;
  io.spi_mode = 0;
  io.pclk_hz = 40 * 1000 * 1000;
  io.trans_queue_depth = 10;
  io.on_color_trans_done = done;
  io.user_ctx = ctx;
  io.lcd_cmd_bits = 32;
  io.lcd_param_bits = 8;
  io.flags.quad_mode = true;
  esp_lcd_panel_io_handle_t ioHandle = nullptr;
  if (esp_lcd_new_panel_io_spi((esp_lcd_spi_bus_handle_t)SPI2_HOST, &io, &ioHandle) != ESP_OK) return false;

  sh8601_vendor_config_t vendor = {};
  vendor.init_cmds = knob_panel_init_cmds(&vendor.init_cmds_size);
  vendor.flags.use_qspi_interface = 1;
  esp_lcd_panel_dev_config_t config = {};
  config.reset_gpio_num = LCD_RST;
  config.rgb_ele_order = LCD_RGB_ELEMENT_ORDER_RGB;
  config.bits_per_pixel = 16;
  config.vendor_config = &vendor;
  if (esp_lcd_new_panel_sh8601(ioHandle, &config, panel) != ESP_OK) return false;
  if (esp_lcd_panel_reset(*panel) != ESP_OK) return false;
  return esp_lcd_panel_init(*panel) == ESP_OK;
}

// ---- Backlight (PWM, as in Waveshare's lcd_bl_pwm_bsp.c) -------------------

void initBacklight(int percent) {
  ledcAttach(LCD_BACKLIGHT, 50000, 8);
  setBacklight(percent);
}

void setBacklight(int percent) {
  if (percent < 0) percent = 0;
  if (percent > 100) percent = 100;
  ledcWrite(LCD_BACKLIGHT, uint32_t(percent) * 255 / 100);
}

// ---- Touch (CST816) -------------------------------------------------------

bool initTouch() {
  if (!Wire.begin(TOUCH_SDA, TOUCH_SCL, 300000)) return false;
  Wire.setTimeOut(50);
  Wire.beginTransmission(TOUCH_ADDR);
  Wire.write(0x00);  // Register 0: work mode.
  Wire.write(0x00);  // Normal mode.
  return Wire.endTransmission() == 0;
}

static bool hapticWrite(uint8_t reg, uint8_t value) {
  Wire.beginTransmission(HAPTIC_ADDR);
  Wire.write(reg);
  Wire.write(value);
  return Wire.endTransmission() == 0;
}

static int hapticRead(uint8_t reg) {
  Wire.beginTransmission(HAPTIC_ADDR);
  Wire.write(reg);
  if (Wire.endTransmission(false) != 0) return -1;
  if (Wire.requestFrom(HAPTIC_ADDR, uint8_t(1)) != 1) return -1;
  return Wire.read();
}

static bool hapticReady = false;

// Same set-up as the SensorLib DRV2605 driver in Waveshare's demo.
bool initHaptics() {
  int status = hapticRead(0x00);
  if (status < 0) return false;
  int id = status >> 5;  // 3 = DRV2605, 4 = DRV2604, 6 = DRV2604L, 7 = DRV2605L.
  if (id != 3 && id != 4 && id != 6 && id != 7) return false;
  bool ok = hapticWrite(0x01, 0x00)    // Mode: out of standby, internal trigger.
         && hapticWrite(0x02, 0x00)    // No real-time playback.
         && hapticWrite(0x04, 1)       // Waveform 1: strong click...
         && hapticWrite(0x05, 0)       // ...then end.
         && hapticWrite(0x0D, 0) && hapticWrite(0x0E, 0) && hapticWrite(0x0F, 0) && hapticWrite(0x10, 0)
         && hapticWrite(0x13, 0x64)
         && hapticWrite(0x03, 1);      // Effect library 1 (ERM).
  int feedback = hapticRead(0x1A), control3 = hapticRead(0x1D);
  if (!ok || feedback < 0 || control3 < 0) return false;
  ok = hapticWrite(0x1A, uint8_t(feedback & 0x7F))     // ERM motor, not LRA.
    && hapticWrite(0x1D, uint8_t(control3 | 0x20));    // Open loop.
  hapticReady = ok;
  return ok;
}

void playHaptic(uint8_t effect) {
  if (!hapticReady) return;
  hapticWrite(0x04, effect);
  hapticWrite(0x05, 0);
  hapticWrite(0x0C, 1);  // Go.
}

bool readTouch(uint16_t* x, uint16_t* y) {
  Wire.beginTransmission(TOUCH_ADDR);
  Wire.write(0x00);
  if (Wire.endTransmission(false) != 0) return false;
  uint8_t d[7] = {0};
  if (Wire.requestFrom(TOUCH_ADDR, uint8_t(7)) != 7) return false;
  for (auto& b : d) b = Wire.read();
  if ((d[2] & 0x0F) == 0) return false;  // Number of touch points.
  *x = uint16_t((d[3] & 0x0F) << 8 | d[4]);
  *y = uint16_t((d[5] & 0x0F) << 8 | d[6]);
  return *x < WIDTH && *y < HEIGHT;
}

// ---- Knob -----------------------------------------------------------------
// Same rule as Waveshare's bidi_switch_knob.c: a click counts when a line
// goes back high after being seen low on at least two polls in a row.

namespace {
struct Line {
  uint8_t pin, level = 1, lowPolls = 0;  // lowPolls: polls seen low in a row.
  bool poll() {
    uint8_t now = digitalRead(pin) ? 1 : 0;
    bool click = false;
    if (now == 0) {
      lowPolls = level == 0 ? (lowPolls < 255 ? lowPolls + 1 : 255) : 1;
    } else if (level == 0) {
      click = lowPolls >= 2;
      lowPolls = 0;
    }
    level = now;
    return click;
  }
};
Line lineA{KNOB_A}, lineB{KNOB_B};
}  // namespace

void initKnob() {
  pinMode(KNOB_A, INPUT_PULLUP);
  pinMode(KNOB_B, INPUT_PULLUP);
  lineA.level = digitalRead(KNOB_A);
  lineB.level = digitalRead(KNOB_B);
}

int pollKnob() {
  int step = 0;
  if (lineA.poll()) step++;
  if (lineB.poll()) step--;
  return step;
}

}  // namespace board
