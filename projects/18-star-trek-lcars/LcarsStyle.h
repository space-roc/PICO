#pragma once
#include <stdint.h>

// LCARS design tokens. See LCARS_SCHEMA.md for the meaning of each one.
namespace lcars {

constexpr uint16_t rgb565(uint32_t hex) {
  return uint16_t(((hex >> 8) & 0xF800) | ((hex >> 5) & 0x07E0) | ((hex >> 3) & 0x001F));
}

// Palette (fan approximations of late-TNG on-screen colours).
constexpr uint16_t BLACK = rgb565(0x000000);
constexpr uint16_t ORANGE = rgb565(0xFF9900);
constexpr uint16_t PEACH = rgb565(0xFF9966);
constexpr uint16_t TAN = rgb565(0xFFCC99);
constexpr uint16_t LILAC = rgb565(0xCC99CC);
constexpr uint16_t VIOLET = rgb565(0x9999FF);
constexpr uint16_t ICE = rgb565(0x99CCFF);
constexpr uint16_t RED = rgb565(0xCC6666);
constexpr uint16_t RING_DIM = rgb565(0x2A2A44);
constexpr uint16_t RING_MARK = rgb565(0x55446A);
constexpr uint16_t OFFLINE = rgb565(0x5A5A6E);

// Geometry, in pixels.
constexpr int GAP = 4;
constexpr int BAR = 21;
constexpr int ARM = 44;
constexpr float ELBOW_OUTER = 44;
constexpr float ELBOW_INNER = 18;
constexpr float PILL = BAR / 2.0f;
constexpr float RING_IN = 186;
constexpr float RING_OUT = 200;
constexpr float SAFE_RADIUS = 180;

}  // namespace lcars
