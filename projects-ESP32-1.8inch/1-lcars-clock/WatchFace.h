#pragma once
#include <math.h>
#include <stdint.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <time.h>
#include "Chrono.h"
#include "LcarsStyle.h"
#include "SkySprites.h"
#include "SkyStars.h"
#include "SkyView.h"
#include "Countdown.h"
#include "Facts.h"
#include "SatTrack.h"
#include "Stopwatch.h"
#include "TinyFont.h"

// LCARS screens for the 360 x 360 round panel: the digital and analogue
// clock faces, the rotary menu, the stopwatch, the timer, the sky, the
// Starlink satellites and Star Trek facts. Pure drawing code with no
// Arduino dependency: the sketch fills in a State, and tests.cpp renders the
// same screens on a PC.
namespace face {
using namespace lcars;
constexpr int SIZE = 360;
constexpr float CENTER = 180.0f;

// Large HH:MM and seconds digit sizes (stroke font unit and line width).
constexpr float BIG_UNIT = 7, BIG_STROKE = 7;
constexpr float SMALL_UNIT = 4, SMALL_STROKE = 4.5f;
constexpr float BIG_TOP = 117;  // Top of the HH:MM digits; seconds share their baseline.
constexpr float MID_UNIT = 5, MID_STROKE = 5.5f;  // Timer HH:MM:SS.

enum class Source : uint8_t { None, Usb, Ntp };

// Which screen to draw. Each has its own cached static layer in Renderer.
enum class View : uint8_t { Digital, Analogue, Menu, Stopwatch, Sky, Timer, Sats, Facts };
constexpr int VIEW_COUNT = 8;

// Menu entries, in the order they sit round the menu (first at the top,
// then clockwise).
enum MenuItem : int { MENU_CLOCK, MENU_STOPWATCH, MENU_TIMER, MENU_SKY, MENU_SATS, MENU_FACTS, MENU_COUNT };

// Sky bodies, in SkyPositions order.
constexpr int SKY_BODIES = 9;

struct State {
  bool timeValid = false;
  tm t{};                 // Time to show (local or UTC, already converted).
  bool utc = false;
  char zone[8] = "GMT";   // GMT, BST or UTC.
  chrono_util::Link link = chrono_util::Link::Off;
  Source source = Source::None;
  char status[32] = "";
  uint16_t statusColour = TAN;
  uint32_t animMs = 0;    // Free-running clock for blinking and scanning.
  int milliseconds = 0;   // Within the current second, for the sweeping hand.
  View view = View::Digital;

  int menuCurrent = MENU_CLOCK;  // Menu: the app you came from, outlined.

  // Stopwatch screen.
  uint32_t swElapsedMs = 0;
  uint32_t swLapMs = 0;      // Current lap so far.
  uint32_t swLastLapMs = 0;  // Last completed lap.
  int swLapCount = 0;        // Completed laps.
  bool swRunning = false;

  // Sky screen: where the view points, and where each body is.
  float skyAz = 180, skyAlt = 90, skyFov = sky::FOV_MAX;
  bool skyValid = false;     // Body positions are known and recent.
  bool skyStars = true;      // STARS button: stars and constellations shown.
  bool skyStarsValid = false; // skyMatrix is set.
  float skyMatrix[9] = {};   // J2000 equatorial to east/north/up (rows), for stars.
  uint32_t skyGeneration = 0; // Counts updates of skyMatrix.

  // Countdown timer screen.
  uint32_t tmLeftMs = 0, tmSetMs = 0;
  bool tmRunning = false, tmFinished = false, tmPaused = false;
  int tmField = countdown::MINUTES;  // Field the knob sets.
  float skyBodyAz[SKY_BODIES] = {}, skyBodyAlt[SKY_BODIES] = {};

  // Satellites screen. Its view uses the sky fields above (the sketch keeps
  // a separate aim for each of the two screens).
  const sat::Store* satStore = nullptr;
  double satUtc = 0;           // Now, with milliseconds.
  float satSun[3] = {};        // Unit vector to the Sun, TEME frame.
  bool satSunValid = false;
  uint32_t satSelected = 0;    // Catalogue number of the satellite tracked, 0 = none.
  int satSelectedIndex = -1;   // Where it was last found in the store (a hint).
  char satStatus[32] = "";     // Catalogue state, shown when there are no positions.
  double obsLat = 54.0, obsLon = -1.2, obsHeight = 0;  // Observer (WatchConfig.h).

  // Facts screen: which fact shows.
  int factIndex = 0;
};

// ---- Pixels and blending -------------------------------------------------

// Blend two RGB565 colours; alpha 0..1 is quantised to 32 steps.
// q is the foreground coverage in 32nds (0..32).
__attribute__((always_inline)) inline uint16_t blendQ(uint16_t bg, uint16_t fg, int q) {
  uint32_t a = uint32_t(q);
  uint32_t b = (bg | (uint32_t(bg) << 16)) & 0x07E0F81F;
  uint32_t f = (fg | (uint32_t(fg) << 16)) & 0x07E0F81F;
  uint32_t r = ((f * a + b * (32 - a)) >> 5) & 0x07E0F81F;
  return uint16_t(r | (r >> 16));
}
__attribute__((always_inline)) inline uint16_t blend(uint16_t bg, uint16_t fg, float alpha) {
  if (alpha >= 1) return fg;
  if (alpha <= 0) return bg;
  return blendQ(bg, fg, int(alpha * 32 + 0.5f));
}

// The panel wants each RGB565 pixel with its bytes swapped. When this is set,
// every write stores swapped pixels, so frames go straight to the display
// without a separate 260 KB swap pass. Colours in code stay normal RGB565.
inline bool panelByteSwap = false;
__attribute__((always_inline)) inline uint16_t panelOrder(uint16_t c) {
  return panelByteSwap ? uint16_t((c >> 8) | (c << 8)) : c;
}
// Write colour over a stored pixel with coverage alpha (0..1).
inline void paint(uint16_t& p, uint16_t colour, float alpha) {
  p = alpha >= 1 ? panelOrder(colour) : panelOrder(blend(panelOrder(p), colour, alpha));
}
// Same with coverage in 32nds; 32 gives exactly colour.
inline void paintQ(uint16_t& p, uint16_t colour, int q) {
  p = panelOrder(blendQ(panelOrder(p), colour, q));
}

// Vector length. Plain sqrtf: newlib's hypotf guards against overflow in
// software and is several times slower on the ESP32; our values are small.
inline float length(float x, float y) { return sqrtf(x * x + y * y); }

// Fill every pixel whose signed distance (negative inside) is below half a
// pixel. The distance gives anti-aliased edges for free.
template <class F>
void fillSdf(uint16_t* px, int x0, int y0, int x1, int y1, uint16_t colour, F sdf) {
  if (x0 < 0) x0 = 0;
  if (y0 < 0) y0 = 0;
  if (x1 > SIZE - 1) x1 = SIZE - 1;
  if (y1 > SIZE - 1) y1 = SIZE - 1;
  for (int y = y0; y <= y1; y++)
    for (int x = x0; x <= x1; x++) {
      float a = 0.5f - sdf(x + 0.5f, y + 0.5f);
      if (a <= 0) continue;
      paint(px[y * SIZE + x], colour, a);
    }
}

// Box with edges at x0..x1, y0..y1 and a separate radius for each corner.
inline float sdRoundBox(float x, float y, float x0, float y0, float x1, float y1,
                        float tl, float tr, float br, float bl) {
  float qx = x - (x0 + x1) / 2, qy = y - (y0 + y1) / 2;
  float r = qx > 0 ? (qy > 0 ? br : tr) : (qy > 0 ? bl : tl);
  float ax = fabsf(qx) - (x1 - x0) / 2 + r, ay = fabsf(qy) - (y1 - y0) / 2 + r;
  float ox = fmaxf(ax, 0), oy = fmaxf(ay, 0);
  return fminf(fmaxf(ax, ay), 0) + sqrtf(ox * ox + oy * oy) - r;
}

inline void box(uint16_t* px, int x0, int y0, int x1, int y1, uint16_t colour,
                float tl = 0, float tr = 0, float br = 0, float bl = 0) {
  fillSdf(px, x0 - 1, y0 - 1, x1, y1, colour, [=](float x, float y) {
    return sdRoundBox(x, y, x0, y0, x1, y1, tl, tr, br, bl);
  });
}

// LCARS elbow: a vertical arm (width arm) and a horizontal bar (height bar)
// joined by a large outer curve and a small inner curve. top = bar at the top.
inline void elbow(uint16_t* px, int x0, int y0, int x1, int y1, int arm, int bar,
                  float outerR, float innerR, bool top, uint16_t colour) {
  fillSdf(px, x0 - 1, y0 - 1, x1, y1, colour, [=](float x, float y) {
    float pad = innerR + 4;
    float outer = top ? sdRoundBox(x, y, x0, y0, x1, y1, outerR, 0, 0, 0)
                      : sdRoundBox(x, y, x0, y0, x1, y1, 0, 0, 0, outerR);
    float inner = top ? sdRoundBox(x, y, x0 + arm, y0 + bar, x1 + pad, y1 + pad, innerR, 0, 0, 0)
                      : sdRoundBox(x, y, x0 + arm, y0 - pad, x1 + pad, y1 - bar, 0, 0, 0, innerR);
    return fmaxf(outer, -inner);
  });
}

// Same pixels as box() with all four corners of radius (y1 - y0) / 2, but
// the straight middle is filled directly; only the round ends need the
// distance maths.
inline void pill(uint16_t* px, int x0, int y0, int x1, int y1, uint16_t colour) {
  const float r = (y1 - y0) / 2.0f;
  auto sdf = [=](float x, float y) { return sdRoundBox(x, y, x0, y0, x1, y1, r, r, r, r); };
  int b0 = int(ceilf(x0 + r)), b1 = int(floorf(x1 - r));  // Columns of the straight middle.
  fillSdf(px, x0 - 1, y0 - 1, b0 - 1, y1, colour, sdf);
  fillSdf(px, b1, y0 - 1, x1, y1, colour, sdf);
  fillSdf(px, b0, y0 - 1, b1 - 1, y0 - 1, colour, sdf);  // Edge rows (normally empty).
  fillSdf(px, b0, y1, b1 - 1, y1, colour, sdf);
  const uint16_t c = panelOrder(colour);
  for (int y = y0 < 0 ? 0 : y0; y < y1 && y < SIZE; y++)
    for (int x = b0 < 0 ? 0 : b0; x < b1 && x < SIZE; x++) px[y * SIZE + x] = c;
}

inline void disc(uint16_t* px, float cx, float cy, float r, uint16_t colour) {
  fillSdf(px, int(cx - r - 1), int(cy - r - 1), int(cx + r + 1), int(cy + r + 1), colour,
          [=](float x, float y) { return length(x - cx, y - cy) - r; });
}

// ---- Text ----------------------------------------------------------------

// 5 x 7 pixel font, stretched sx wide and sy tall (2 x 3 gives a condensed look).
inline int textWidth(const char* s, int sx) {
  int n = int(strlen(s));
  return n ? n * 6 * sx - sx : 0;
}
inline void text(uint16_t* px, int x, int y, const char* s, uint16_t colour, int sx, int sy) {
  for (; *s; s++, x += 6 * sx) {
    const uint8_t* g = glyph(*s);
    for (int col = 0; col < 5; col++)
      for (int row = 0; row < 7; row++)
        if (g[col] & (1 << row))
          for (int yy = 0; yy < sy; yy++)
            for (int xx = 0; xx < sx; xx++) {
              int X = x + col * sx + xx, Y = y + row * sy + yy;
              if (X >= 0 && Y >= 0 && X < SIZE && Y < SIZE) px[Y * SIZE + X] = panelOrder(colour);
            }
  }
}
inline void textRight(uint16_t* px, int right, int y, const char* s, uint16_t colour, int sx, int sy) {
  text(px, right - textWidth(s, sx), y, s, colour, sx, sy);
}
inline void textCentred(uint16_t* px, int y, const char* s, uint16_t colour, int sx, int sy) {
  text(px, int(CENTER) - textWidth(s, sx) / 2, y, s, colour, sx, sy);
}

// Stroke digits for the large time. Points are in half units on a 4 x 8 unit
// grid (x 0..8, y 0..16); -1 lifts the pen, -2 ends the glyph.
inline const int8_t* strokeGlyph(char ch) {
  static const int8_t d0[] = {2,0, 6,0, 8,2, 8,14, 6,16, 2,16, 0,14, 0,2, 2,0, -2};
  static const int8_t d1[] = {2,3, 5,0, 5,16, -2};
  static const int8_t d2[] = {0,2, 2,0, 6,0, 8,2, 8,6, 0,16, 8,16, -2};
  static const int8_t d3[] = {0,2, 2,0, 6,0, 8,2, 8,6, 6,8, 2,8, -1, 6,8, 8,10, 8,14, 6,16, 2,16, 0,14, -2};
  static const int8_t d4[] = {6,16, 6,0, 0,11, 8,11, -2};
  static const int8_t d5[] = {8,0, 0,0, 0,7, 6,7, 8,9, 8,14, 6,16, 2,16, 0,14, -2};
  static const int8_t d6[] = {7,0, 2,0, 0,2, 0,14, 2,16, 6,16, 8,14, 8,9, 6,7, 0,7, -2};
  static const int8_t d7[] = {0,0, 8,0, 8,2, 3,16, -2};
  static const int8_t d8[] = {2,0, 6,0, 8,2, 8,6, 6,8, 2,8, 0,6, 0,2, 2,0, -1,
                              2,8, 0,10, 0,14, 2,16, 6,16, 8,14, 8,10, 6,8, -2};
  static const int8_t d9[] = {1,16, 6,16, 8,14, 8,2, 6,0, 2,0, 0,2, 0,7, 2,9, 8,9, -2};
  static const int8_t dash[] = {1,8, 7,8, -2};
  static const int8_t* digits[] = {d0, d1, d2, d3, d4, d5, d6, d7, d8, d9};
  if (ch >= '0' && ch <= '9') return digits[ch - '0'];
  if (ch == '-') return dash;
  return nullptr;
}

inline float segmentDistance(float x, float y, const float* s) {
  float dx = s[2] - s[0], dy = s[3] - s[1];
  float len2 = dx * dx + dy * dy;
  float t = len2 > 0 ? ((x - s[0]) * dx + (y - s[1]) * dy) / len2 : 0;
  t = t < 0 ? 0 : (t > 1 ? 1 : t);
  return length(x - (s[0] + t * dx), y - (s[1] + t * dy));
}

// Draw one stroke glyph with its top-left grid corner at (ox, oy), computing
// every pixel's distance to every stroke. Accurate but slow on the ESP32.
inline void strokeCharDirect(uint16_t* px, char ch, float ox, float oy, float unit, float width, uint16_t colour) {
  const int8_t* g = strokeGlyph(ch);
  if (!g) return;
  float segs[24][4];
  int n = 0;
  float lx = 0, ly = 0;
  bool pen = false;
  for (const int8_t* p = g; *p != -2;) {
    if (*p == -1) { pen = false; p++; continue; }
    float x = ox + p[0] * unit * 0.5f, y = oy + p[1] * unit * 0.5f;
    p += 2;
    if (pen && n < 24) { segs[n][0] = lx; segs[n][1] = ly; segs[n][2] = x; segs[n][3] = y; n++; }
    lx = x; ly = y; pen = true;
  }
  float hw = width / 2;
  fillSdf(px, int(ox - hw - 1), int(oy - hw - 1), int(ox + 4 * unit + hw + 1), int(oy + 8 * unit + hw + 1),
          colour, [&](float x, float y) {
            float d = 1e9f;
            for (int i = 0; i < n; i++) d = fminf(d, segmentDistance(x, y, segs[i]));
            return d - hw;
          });
}

// Coverage (0..32 per pixel) of one glyph drawn at an integer origin. It is
// worked out once per glyph and size, then reused, giving the same pixels as
// strokeCharDirect at a fraction of the cost.
struct GlyphCoverage {
  char ch = 0;
  float unit = 0, width = 0;
  int x0 = 0, y0 = 0, w = 0, h = 0;  // Pixel box relative to the origin.
  uint8_t* q = nullptr;
};

// Allocates the glyph cache. The firmware points this at PSRAM, keeping the
// small internal RAM free for Wi-Fi and TLS.
inline void* (*cacheAlloc)(size_t) = malloc;

inline GlyphCoverage* glyphCoverage(char ch, float unit, float width) {
  static GlyphCoverage cache[40];
  static int used = 0;
  for (int i = 0; i < used; i++)
    if (cache[i].ch == ch && cache[i].unit == unit && cache[i].width == width) return &cache[i];
  if (used == int(sizeof cache / sizeof cache[0])) return nullptr;
  const int8_t* g = strokeGlyph(ch);
  float hw = width / 2;
  GlyphCoverage c;
  c.ch = ch; c.unit = unit; c.width = width;
  // Same box as strokeCharDirect's fillSdf call for an integer origin.
  c.x0 = int(floorf(-hw - 1)); c.y0 = c.x0;
  c.w = int(floorf(4 * unit + hw + 1)) - c.x0 + 1;
  c.h = int(floorf(8 * unit + hw + 1)) - c.y0 + 1;
  c.q = static_cast<uint8_t*>(cacheAlloc(size_t(c.w) * c.h));
  if (!c.q) return nullptr;
  float segs[24][4];
  int n = 0;
  float lx = 0, ly = 0;
  bool pen = false;
  for (const int8_t* p = g; *p != -2;) {
    if (*p == -1) { pen = false; p++; continue; }
    float x = p[0] * unit * 0.5f, y = p[1] * unit * 0.5f;
    p += 2;
    if (pen && n < 24) { segs[n][0] = lx; segs[n][1] = ly; segs[n][2] = x; segs[n][3] = y; n++; }
    lx = x; ly = y; pen = true;
  }
  for (int j = 0; j < c.h; j++)
    for (int i = 0; i < c.w; i++) {
      float x = c.x0 + i + 0.5f, y = c.y0 + j + 0.5f, d = 1e9f;
      for (int k = 0; k < n; k++) d = fminf(d, segmentDistance(x, y, segs[k]));
      float a = 0.5f - (d - hw);
      c.q[j * c.w + i] = a <= 0 ? 0 : a >= 1 ? 32 : uint8_t(int(a * 32 + 0.5f));
    }
  cache[used] = c;
  return &cache[used++];
}

inline void strokeChar(uint16_t* px, char ch, float ox, float oy, float unit, float width, uint16_t colour) {
  if (!strokeGlyph(ch)) return;
  if (ox == floorf(ox) && oy == floorf(oy)) {
    GlyphCoverage* c = glyphCoverage(ch, unit, width);
    int bx = c ? int(ox) + c->x0 : -1, by = c ? int(oy) + c->y0 : -1;
    if (c && bx >= 0 && by >= 0) {
      for (int j = 0; j < c->h; j++) {
        int Y = by + j;
        if (Y >= SIZE) break;
        for (int i = 0; i < c->w; i++) {
          int X = bx + i, q = c->q[j * c->w + i];
          if (q && X < SIZE) paintQ(px[Y * SIZE + X], colour, q);
        }
      }
      return;
    }
  }
  strokeCharDirect(px, ch, ox, oy, unit, width, colour);
}

// ---- Face ----------------------------------------------------------------

inline uint16_t ringColour(const State& s, int seg) {
  uint16_t colour = seg % 5 == 0 ? RING_MARK : RING_DIM;
  // Static minute track: quarters orange, other hours lilac.
  auto track = [&] {
    if (seg % 15 == 0) colour = ORANGE;
    else if (seg % 5 == 0) colour = LILAC;
  };
  // Seconds filling round from the top.
  auto fill = [&](int second) {
    if (seg < second) colour = ORANGE;
    else if (seg == second) colour = PEACH;
  };
  if (s.view == View::Menu) {
    track();
    return colour;
  }
  if (s.view == View::Stopwatch) {
    if (s.swElapsedMs > 0) fill(int(s.swElapsedMs / 1000 % 60));
    return colour;
  }
  if (s.view == View::Timer) {
    if (s.tmFinished) {  // Time up: the whole ring flashes.
      colour = (s.animMs / 300) % 2 ? RED : (seg % 5 == 0 ? RING_MARK : RING_DIM);
    } else if (s.tmSetMs > 0) {
      // Time left, as a share of the set time, filling from the top.
      int lit = int((uint64_t(s.tmLeftMs) * 60 + s.tmSetMs - 1) / s.tmSetMs);
      if (seg < lit) colour = seg % 5 == 0 ? PEACH : ORANGE;
    }
    return colour;
  }
  if (s.view == View::Sky || s.view == View::Sats) {
    // Zoom gauge: dark for the whole sky, filling as the knob zooms in.
    int lit = int(sky::zoomFraction(s.skyFov) * 60 + 0.5f);
    if (seg < lit) colour = seg % 5 == 0 ? PEACH : ORANGE;
    return colour;
  }
  int second = s.timeValid ? s.t.tm_sec : -1;
  if (s.view == View::Analogue && second >= 0) {
    track();
  } else if (second >= 0) {
    fill(second);
  } else {
    int scan = int((s.animMs / 40) % 60);  // Sweep while waiting for time.
    int behind = (scan - seg + 60) % 60;
    if (behind < 6) colour = blend(RING_DIM, ORANGE, 1.0f - behind / 6.0f);
  }
  return colour;
}

// Calls visit(pixelIndex, segment, coverage 0..32) for every ring pixel. The
// geometry never changes, so Renderer stores the result in a table once.
template <class F>
void forEachRingPixel(F visit) {
  constexpr float GAP_DEGREES = 1.6f, HALF_SPAN = 3.0f - GAP_DEGREES / 2;
  constexpr float MID = (RING_IN + RING_OUT) / 2, HALF_WIDTH = (RING_OUT - RING_IN) / 2;
  for (int y = 0; y < SIZE; y++) {
    float dy = y + 0.5f - CENTER;
    for (int x = 0; x < SIZE; x++) {
      float dx = x + 0.5f - CENTER, r2 = dx * dx + dy * dy;
      if (r2 < (RING_IN - 1) * (RING_IN - 1) || r2 > (RING_OUT + 1) * (RING_OUT + 1)) continue;
      float r = sqrtf(r2);
      float angle = atan2f(dx, -dy) * 57.2957795f;  // 0 at top, clockwise.
      if (angle < 0) angle += 360;
      int seg = int(angle / 6) % 60;
      float local = angle - seg * 6 - 3;
      float d = fmaxf((fabsf(local) - HALF_SPAN) * r * 0.01745329f, fabsf(r - MID) - HALF_WIDTH);
      float a = 0.5f - d;
      if (a <= 0) continue;
      visit(y * SIZE + x, seg, a >= 1 ? 32 : int(a * 32 + 0.5f));
    }
  }
}

// Ring drawn directly (reference path, used by drawFace and the tests).
inline void secondsRing(uint16_t* px, const State& s) {
  uint16_t colours[60];
  for (int i = 0; i < 60; i++) colours[i] = ringColour(s, i);
  forEachRingPixel([&](int index, int seg, int q) { paintQ(px[index], colours[seg], q); });
}

static const char* const DAYS[] = {"SUN", "MON", "TUE", "WED", "THU", "FRI", "SAT"};
static const char* const MONTHS[] = {"JAN", "FEB", "MAR", "APR", "MAY", "JUN",
                                     "JUL", "AUG", "SEP", "OCT", "NOV", "DEC"};

inline uint16_t linkColour(const State& s) {
  switch (s.link) {
    case chrono_util::Link::Syncing: return (s.animMs / 500) % 2 ? ORANGE : PEACH;
    case chrono_util::Link::Synced: return ICE;
    case chrono_util::Link::Stale: return RED;
    default: return OFFLINE;
  }
}

inline const char* sourceCode(const State& s) {
  if (s.source == Source::Ntp) return "NTP";
  if (s.source == Source::Usb) return "USB";
  return s.link == chrono_util::Link::Off ? "OFF" : "NTP";
}

inline void formatStardateLine(char* out, size_t size, const tm& t) {
  char sd[16];
  chrono_util::formatStardate(sd, sizeof sd,
      chrono_util::stardate(t.tm_year + 1900, t.tm_yday, t.tm_hour, t.tm_min, t.tm_sec));
  snprintf(out, size, "STARDATE %s", sd);
}

// ---- Digital face ------------------------------------------------------------
// Static layer: shapes that change at most once a minute (frame, HH:MM).
// Live layer: everything else, cheap enough to draw every frame.

inline void drawDigitalStatic(uint16_t* px, const State& s) {
  const tm& t = s.t;
  // Top row: elbow, lilac block, title.
  elbow(px, 50, 84, 150, 126, ARM, BAR, ELBOW_OUTER, ELBOW_INNER, true, ORANGE);
  box(px, 154, 84, 166, 84 + BAR, LILAC);
  text(px, 172, 84, "CHRONOMETER", ORANGE, 2, 3);
  box(px, 50, 130, 90, 174, VIOLET);
  // Bottom row: elbow, peach block, violet pill.
  elbow(px, 50, 226, 150, 268, ARM, BAR, ELBOW_OUTER, ELBOW_INNER, false, ORANGE);
  box(px, 154, 268 - BAR, 184, 268, PEACH);
  box(px, 188, 268 - BAR, 262, 268, VIOLET, 0, PILL, PILL, 0);

  // Large time.
  const float top = BIG_TOP, left = 104, advance = 40, colonGap = 16;
  char hhmm[5] = {'-', '-', '-', '-', 0};
  if (s.timeValid) snprintf(hhmm, sizeof hhmm, "%02d%02d", t.tm_hour, t.tm_min);
  uint16_t digitColour = s.timeValid ? ORANGE : RED;
  for (int i = 0; i < 4; i++) {
    float x = left + i * advance + (i >= 2 ? colonGap : 0);
    strokeChar(px, hhmm[i], x, top, BIG_UNIT, BIG_STROKE, digitColour);
  }
  float colonX = left + 2 * advance + 2;
  disc(px, colonX, top + 17, 4, PEACH);
  disc(px, colonX, top + 39, 4, PEACH);
}

inline void drawDigitalLive(uint16_t* px, const State& s) {
  const tm& t = s.t;
  int year = t.tm_year + 1900;
  char buf[32];
  textCentred(px, 62, s.utc ? "UNIVERSAL TIME" : "LOCAL TIME", TAN, 1, 2);
  box(px, 50, 178, 90, 222, linkColour(s));

  // Black codes on the blocks (right-aligned, LCARS style).
  if (s.timeValid) {
    snprintf(buf, sizeof buf, "%03d", t.tm_yday + 1);
    textRight(px, 86, 111, buf, BLACK, 1, 2);
    snprintf(buf, sizeof buf, "W%02d", chrono_util::isoWeek(year, t.tm_yday, t.tm_wday));
    textRight(px, 86, 230, buf, BLACK, 1, 2);
    snprintf(buf, sizeof buf, "%04d", year);
    textRight(px, 254, 272 - BAR, buf, BLACK, 1, 2);
  }
  textRight(px, 86, 156, s.zone, BLACK, 1, 2);
  textRight(px, 86, 204, sourceCode(s), BLACK, 1, 2);

  // Seconds, bottom-aligned with HH:MM (digits are 8 units tall).
  char ss[3] = {'-', '-', 0};
  if (s.timeValid) snprintf(ss, sizeof ss, "%02d", t.tm_sec);
  for (int i = 0; i < 2; i++)
    strokeChar(px, ss[i], 282 + i * 22, BIG_TOP + 8 * BIG_UNIT - 8 * SMALL_UNIT, SMALL_UNIT, SMALL_STROKE,
               s.timeValid ? PEACH : RED);

  // Date and stardate.
  if (s.timeValid) {
    snprintf(buf, sizeof buf, "%s %02d %s", DAYS[t.tm_wday % 7], t.tm_mday, MONTHS[t.tm_mon % 12]);
    text(px, 104, 184, buf, LILAC, 2, 3);
    formatStardateLine(buf, sizeof buf, t);
    text(px, 104, 211, buf, ICE, 2, 3);
  } else {
    text(px, 104, 184, "AWAITING", RED, 2, 3);
    text(px, 104, 211, "TIME SIGNAL", RED, 2, 3);
  }
  // Status line under the frame.
  textCentred(px, 276, s.status, s.statusColour, 1, 2);
}

// ---- Analogue face ---------------------------------------------------------

struct Arc { float from, to; uint16_t colour; bool roundFrom, roundTo; };

// Curved LCARS bars between two radii. Angles in degrees, 0 at the top,
// clockwise. Ends are square (block gap) or rounded (pill end).
inline void arcBars(uint16_t* px, float rIn, float rOut, const Arc* arcs, int count) {
  const float mid = (rIn + rOut) / 2, hw = (rOut - rIn) / 2;
  const float capDegrees = hw / mid * 57.2957795f;
  struct Prepared { float centre, half, cap[2][2]; bool round[2]; };
  Prepared prep[16];
  if (count > 16) count = 16;
  for (int i = 0; i < count; i++) {
    // A rounded end = the square bar shortened by the cap radius, plus a disc.
    const Arc& a = arcs[i];
    float from = a.from + (a.roundFrom ? capDegrees : 0), to = a.to - (a.roundTo ? capDegrees : 0);
    prep[i].centre = (from + to) / 2;
    prep[i].half = (to - from) / 2;
    prep[i].round[0] = a.roundFrom;
    prep[i].round[1] = a.roundTo;
    for (int end = 0; end < 2; end++) {
      float e = (end ? to : from) * 0.01745329f;
      prep[i].cap[end][0] = mid * sinf(e);
      prep[i].cap[end][1] = -mid * cosf(e);
    }
  }
  for (int y = 0; y < SIZE; y++) {
    float dy = y + 0.5f - CENTER;
    for (int x = 0; x < SIZE; x++) {
      float dx = x + 0.5f - CENTER, r2 = dx * dx + dy * dy;
      if (r2 < (rIn - 1) * (rIn - 1) || r2 > (rOut + 1) * (rOut + 1)) continue;
      float r = sqrtf(r2), angle = atan2f(dx, -dy) * 57.2957795f;
      if (angle < 0) angle += 360;
      float radial = fabsf(r - mid) - hw;
      for (int i = 0; i < count; i++) {
        const Prepared& p = prep[i];
        float off = angle - p.centre;
        if (off > 180) off -= 360;
        if (off < -180) off += 360;
        float d = fmaxf(radial, (fabsf(off) - p.half) * r * 0.01745329f);
        for (int end = 0; end < 2; end++)
          if (p.round[end]) d = fminf(d, length(dx - p.cap[end][0], dy - p.cap[end][1]) - hw);
        float alpha = 0.5f - d;
        if (alpha <= 0) continue;
        uint16_t& pixel = px[y * SIZE + x];
        paint(pixel, arcs[i].colour, alpha);
      }
    }
  }
}

inline void capsule(uint16_t* px, float x0, float y0, float x1, float y1, float width, uint16_t colour) {
  float hw = width / 2, ex = x1 - x0, ey = y1 - y0;
  float len2 = ex * ex + ey * ey, len = sqrtf(len2);
  float nx = len > 0 ? ex / len : 0, ny = len > 0 ? ey / len : 0;
  float inv = len2 > 0 ? 1 / len2 : 0;  // Divide once per hand, not per pixel.
  int bx0 = int(fminf(x0, x1) - hw - 1), by0 = int(fminf(y0, y1) - hw - 1);
  int bx1 = int(fmaxf(x0, x1) + hw + 1), by1 = int(fmaxf(y0, y1) + hw + 1);
  if (bx0 < 0) bx0 = 0;
  if (by0 < 0) by0 = 0;
  if (bx1 > SIZE - 1) bx1 = SIZE - 1;
  if (by1 > SIZE - 1) by1 = SIZE - 1;
  const float reach = hw + 0.5f;  // Pixels further than this from the line stay untouched.
  for (int y = by0; y <= by1; y++) {
    float py = y + 0.5f;
    // Only the few pixels of this row near the hand's line can be covered;
    // a diagonal hand's bounding box is mostly empty. Overshoot by a pixel
    // each side; the exact test below decides.
    int xa = bx0, xb = bx1;
    if (fabsf(ny) > 1e-3f) {
      float c = (py - y0) * nx;
      float ua = x0 + (c - reach) / ny - 0.5f, ub = x0 + (c + reach) / ny - 0.5f;
      if (ua > ub) { float t = ua; ua = ub; ub = t; }
      if (int(floorf(ua)) - 1 > xa) xa = int(floorf(ua)) - 1;
      if (int(ceilf(ub)) + 1 < xb) xb = int(ceilf(ub)) + 1;
    }
    for (int x = xa; x <= xb; x++) {
      float fx = x + 0.5f;
      float across = fabsf((fx - x0) * ny - (py - y0) * nx) - hw;
      if (across >= 0.5f) continue;
      float t = ((fx - x0) * ex + (py - y0) * ey) * inv;
      t = t < 0 ? 0 : (t > 1 ? 1 : t);
      float a = 0.5f - (length(fx - (x0 + t * ex), py - (y0 + t * ey)) - hw);
      if (a > 0) paint(px[y * SIZE + x], colour, a);
    }
  }
}

// A hand from the centre at angle degrees (0 = 12 o'clock), with a black edge
// so crossing hands stay separated, as LCARS blocks are.
inline void hand(uint16_t* px, float degrees, float length, float tail, float width, uint16_t colour) {
  float a = degrees * 0.01745329f, sx = sinf(a), sy = -cosf(a);
  float x0 = CENTER - sx * tail, y0 = CENTER - sy * tail;
  float x1 = CENTER + sx * length, y1 = CENTER + sy * length;
  capsule(px, x0, y0, x1, y1, width + 6, BLACK);
  capsule(px, x0, y0, x1, y1, width, colour);
}

// Numerals centred on a point, in the small stroke font.
inline void strokeNumber(uint16_t* px, const char* digits, float cx, float cy, float unit, float width, uint16_t colour) {
  int n = int(strlen(digits));
  float advance = unit * 4 + width + 3, total = n * advance - width - 3;
  for (int i = 0; i < n; i++)
    strokeChar(px, digits[i], cx - total / 2 + i * advance, cy - unit * 4, unit, width, colour);
}

// Inner band of curved LCARS bars, with gaps at 12, 3, 6 and 9. Shared by
// the analogue face and the menu.
static const Arc BAND_ARCS[] = {
    {14, 50, ORANGE, true, false},  {53, 76, PEACH, false, true},
    {104, 140, LILAC, true, false}, {143, 166, VIOLET, false, true},
    {194, 230, ORANGE, true, false}, {233, 256, TAN, false, true},
    {284, 320, VIOLET, true, false}, {323, 346, LILAC, false, true}};
constexpr float BAND_IN = 134, BAND_OUT = 148;

inline void drawAnalogueStatic(uint16_t* px, const State&) {
  arcBars(px, BAND_IN, BAND_OUT, BAND_ARCS, 8);
  const float numeralRadius = 141;
  strokeNumber(px, "12", CENTER, CENTER - numeralRadius, 3, 3.5f, ORANGE);
  strokeNumber(px, "3", CENTER + numeralRadius, CENTER, 3, 3.5f, ORANGE);
  strokeNumber(px, "6", CENTER, CENTER + numeralRadius, 3, 3.5f, ORANGE);
  strokeNumber(px, "9", CENTER - numeralRadius, CENTER, 3, 3.5f, ORANGE);
}

inline void drawAnalogueLive(uint16_t* px, const State& s) {
  const tm& t = s.t;
  char buf[32];
  // Zone pill at the top, link pill at the bottom, black codes inside.
  box(px, 150, 74, 210, 74 + BAR, VIOLET, PILL, PILL, PILL, PILL);
  textCentred(px, 78, s.zone, BLACK, 1, 2);
  box(px, 150, 262, 210, 262 + BAR, linkColour(s), PILL, PILL, PILL, PILL);
  textCentred(px, 266, sourceCode(s), BLACK, 1, 2);

  if (s.timeValid) {
    snprintf(buf, sizeof buf, "%s %02d %s", DAYS[t.tm_wday % 7], t.tm_mday, MONTHS[t.tm_mon % 12]);
    textCentred(px, 104, buf, LILAC, 2, 3);
    if (s.status[0] && s.statusColour != TAN) textCentred(px, 238, s.status, s.statusColour, 1, 2);
    else {
      formatStardateLine(buf, sizeof buf, t);
      textCentred(px, 238, buf, ICE, 1, 2);
    }
    float sec = t.tm_sec + s.milliseconds / 1000.0f;
    float minute = t.tm_min + sec / 60;
    float hour = (t.tm_hour % 12) + minute / 60;
    hand(px, hour * 30, 78, 14, 13, ORANGE);
    hand(px, minute * 6, 122, 14, 9, LILAC);
    hand(px, sec * 6, 128, 24, 4, RED);
    disc(px, CENTER, CENTER, 12, BLACK);
    disc(px, CENTER, CENTER, 9, ORANGE);
    disc(px, CENTER, CENTER, 4, BLACK);
  } else {
    textCentred(px, 160, "AWAITING", RED, 2, 3);
    textCentred(px, 186, "TIME SIGNAL", RED, 2, 3);
    textCentred(px, 238, s.status, s.statusColour, 1, 2);
  }
}

// ---- Rotary menu ------------------------------------------------------------
// Apps sit as coloured discs on a circle round a central hub, first at the
// top, then clockwise. Each label sits on the outer side of its disc. Tap an
// app to open it; the one you came from has a peach outline.

constexpr float MENU_ORBIT = 96;   // Distance of each disc from the centre.
constexpr float MENU_DISC = 32;    // Disc radius.
constexpr float MENU_TOUCH = 42;   // Tap radius (a little larger than the disc).

static const char* const MENU_LABELS[MENU_COUNT] = {"CLOCK", "STOPWATCH", "TIMER", "SKY", "STARLINK", "FACTS"};
static const uint16_t MENU_COLOURS[MENU_COUNT] = {ORANGE, LILAC, PEACH, ICE, VIOLET, TAN};

inline void menuItemCentre(int item, float& x, float& y) {
  float a = (item * 360.0f / MENU_COUNT) * 0.01745329f;  // 0 = top, clockwise.
  x = CENTER + MENU_ORBIT * sinf(a);
  y = CENTER - MENU_ORBIT * cosf(a);
}

// Menu item under a tap, or -1.
inline int menuItemAt(int x, int y) {
  for (int i = 0; i < MENU_COUNT; i++) {
    float cx, cy;
    menuItemCentre(i, cx, cy);
    if (length(x + 0.5f - cx, y + 0.5f - cy) <= MENU_TOUCH) return i;
  }
  return -1;
}

// Icons are drawn in black on the item's disc (colour bg). They were designed
// for a disc of radius 44; k scales them to the disc in use.
inline void clockIcon(uint16_t* px, float cx, float cy, uint16_t bg, float k) {
  disc(px, cx, cy, 30 * k, BLACK);
  disc(px, cx, cy, 25 * k, bg);
  capsule(px, cx, cy, cx - 11.3f * k, cy - 6.5f * k, 5 * k, BLACK);  // Hour hand at ten.
  capsule(px, cx, cy, cx + 16.5f * k, cy - 9.5f * k, 4 * k, BLACK);  // Minute hand at two.
  disc(px, cx, cy, 4 * k, BLACK);
}

inline void stopwatchIcon(uint16_t* px, float cx, float cy, uint16_t bg, float k) {
  float by = cy + 5 * k;  // Body centre, lowered to leave room for the crown.
  disc(px, cx, by, 26 * k, BLACK);
  disc(px, cx, by, 21 * k, bg);
  box(px, int(cx - 4 * k), int(by - 33 * k), int(cx + 4 * k), int(by - 25 * k), BLACK);  // Stem.
  float cr = 2 * k;
  box(px, int(cx - 10 * k), int(by - 39 * k), int(cx + 10 * k), int(by - 33 * k), BLACK, cr, cr, cr, cr);  // Crown.
  capsule(px, cx + 18.4f * k, by - 18.4f * k, cx + 23.3f * k, by - 23.3f * k, 6 * k, BLACK);  // Side button.
  capsule(px, cx, by, cx + 8 * k, by - 14 * k, 4 * k, BLACK);  // Hand.
  disc(px, cx, by, 3.5f * k, BLACK);
}

// Crescent moon, a ringed planet and two stars.
inline void skyIcon(uint16_t* px, float cx, float cy, uint16_t bg, float k) {
  float mx = cx - 9 * k, my = cy - 8 * k;
  disc(px, mx, my, 17 * k, BLACK);
  disc(px, mx + 8 * k, my - 6 * k, 15 * k, bg);  // Bite out of the moon.
  float sx = cx + 12 * k, sy = cy + 13 * k, pr = 8 * k;
  // Tilted ring: an ellipse outline, hidden where it passes behind the planet.
  const float ca = cosf(-0.35f), sa = sinf(-0.35f), rx = 17 * k, ry = 5 * k, w = 1.6f * k;
  fillSdf(px, int(sx - rx - 2), int(sy - rx - 2), int(sx + rx + 2), int(sy + rx + 2), BLACK,
          [=](float x, float y) {
            float dx = x - sx, dy = y - sy;
            float u = dx * ca + dy * sa, v = -dx * sa + dy * ca;
            float a = rx / ry, q = sqrtf(u * u + a * a * v * v);
            float g = q > 1e-4f ? sqrtf(u * u + a * a * a * a * v * v) / q : 1;
            float ring = fabsf(q - rx) / g - w;
            float behind = v < 0 ? length(dx, dy) - pr - 1.5f * k : 1e9f;  // Inside planet, back half.
            return fmaxf(ring, -behind);
          });
  // Planet, with a background gap where the front of the ring crosses it.
  fillSdf(px, int(sx - pr - 1), int(sy - pr - 1), int(sx + pr + 1), int(sy + pr + 1), BLACK,
          [=](float x, float y) {
            float dx = x - sx, dy = y - sy;
            float u = dx * ca + dy * sa, v = -dx * sa + dy * ca;
            float a = rx / ry, q = sqrtf(u * u + a * a * v * v);
            float g = q > 1e-4f ? sqrtf(u * u + a * a * a * a * v * v) / q : 1;
            float gap = v > 0 ? fabsf(q - rx) / g - w - 1.4f * k : 1e9f;
            return fmaxf(length(dx, dy) - pr, -gap);
          });
  disc(px, cx + 14 * k, cy - 18 * k, 2.2f * k, BLACK);
  disc(px, cx - 18 * k, cy + 16 * k, 1.8f * k, BLACK);
}

// Hourglass: top and bottom plates, the glass, and sand in the lower bulb.
inline void timerIcon(uint16_t* px, float cx, float cy, uint16_t, float k) {
  const float hw = 15 * k, top = cy - 22 * k, bottom = cy + 22 * k, neck = 2.5f * k;
  float r = 2 * k;
  box(px, int(cx - 19 * k), int(top - 4 * k), int(cx + 19 * k), int(top + 1 * k), BLACK, r, r, r, r);
  box(px, int(cx - 19 * k), int(bottom - 1 * k), int(cx + 19 * k), int(bottom + 4 * k), BLACK, r, r, r, r);
  const float w = 3.2f * k;  // Glass outline width.
  capsule(px, cx - hw, top + 1 * k, cx - neck, cy, w, BLACK);
  capsule(px, cx + hw, top + 1 * k, cx + neck, cy, w, BLACK);
  capsule(px, cx - neck, cy, cx - hw, bottom - 1 * k, w, BLACK);
  capsule(px, cx + neck, cy, cx + hw, bottom - 1 * k, w, BLACK);
  // Sand: a mound in the bottom bulb, and a little left in the top.
  fillSdf(px, int(cx - hw), int(cy), int(cx + hw), int(bottom), BLACK, [=](float x, float y) {
    float slope = fabsf(x - cx) / hw;  // Mound: higher in the middle.
    float surface = bottom - 1 * k - (9 * k) * (1 - slope * slope);
    float inside = fabsf(x - cx) - (neck + (hw - neck) * (y - cy) / (bottom - cy)) + 2.5f * k;
    return fmaxf(surface - y, inside);
  });
  fillSdf(px, int(cx - hw), int(top), int(cx + hw), int(cy), BLACK, [=](float x, float y) {
    float inside = fabsf(x - cx) - (neck + (hw - neck) * (cy - y) / (cy - top)) + 2.5f * k;
    return fmaxf((cy - 9 * k) - y, inside);  // Sand below this level.
  });
}

// A satellite: body and antenna between two solar panels.
inline void satelliteIcon(uint16_t* px, float cx, float cy, uint16_t bg, float k) {
  auto b = [&](float x0, float y0, float x1, float y1, uint16_t c) {
    box(px, int(cx + x0 * k), int(cy + y0 * k), int(cx + x1 * k), int(cy + y1 * k), c);
  };
  b(-31, -9, -12, 10, BLACK);  // Panels...
  b(12, -9, 31, 10, BLACK);
  b(-22.5f, -9, -20.5f, 10, bg);  // ...with a seam each.
  b(20.5f, -9, 22.5f, 10, bg);
  b(-12, -1, 12, 2, BLACK);    // Strut.
  float r = 2.5f * k;
  box(px, int(cx - 7 * k), int(cy - 10 * k), int(cx + 7 * k), int(cy + 12 * k), BLACK, r, r, r, r);  // Body.
  capsule(px, cx, cy - 10 * k, cx, cy - 19 * k, 2.6f * k, BLACK);  // Antenna.
  disc(px, cx, cy - 21 * k, 3.6f * k, BLACK);
}

// An open book: two pages with lines of text.
inline void factsIcon(uint16_t* px, float cx, float cy, uint16_t bg, float k) {
  float r = 3 * k;
  box(px, int(cx - 28 * k), int(cy - 19 * k), int(cx - 2 * k), int(cy + 19 * k), BLACK, r, 0, 0, r);
  box(px, int(cx + 2 * k), int(cy - 19 * k), int(cx + 28 * k), int(cy + 19 * k), BLACK, 0, r, r, 0);
  for (int i = 0; i < 4; i++) {
    float y = cy + (-11 + 7.5f * i) * k;
    box(px, int(cx - 23 * k), int(y), int(cx - (i == 3 ? 14 : 7) * k), int(y + 2.4f * k), bg);
    box(px, int(cx + 7 * k), int(y), int(cx + (i == 1 ? 15 : 23) * k), int(y + 2.4f * k), bg);
  }
}

// Anti-aliased ring between radii rIn and rOut.
inline void annulus(uint16_t* px, float cx, float cy, float rIn, float rOut, uint16_t colour) {
  float mid = (rIn + rOut) / 2, hw = (rOut - rIn) / 2;
  fillSdf(px, int(cx - rOut - 1), int(cy - rOut - 1), int(cx + rOut + 1), int(cy + rOut + 1), colour,
          [=](float x, float y) { return fabsf(length(x - cx, y - cy) - mid) - hw; });
}

constexpr int MENU_TIME_Y = 166;  // Hub: time, between the title pill and the hint.

inline void drawMenuStatic(uint16_t* px, const State&) {
  annulus(px, CENTER, CENTER, MENU_ORBIT - 2, MENU_ORBIT + 2, RING_MARK);  // Orbit track.
  box(px, 136, 138, 224, 138 + BAR, VIOLET, PILL, PILL, PILL, PILL);
  textCentred(px, 142, "MAIN MENU", BLACK, 1, 2);
  textCentred(px, 196, "TAP TO SELECT", TAN, 1, 2);
  const float k = MENU_DISC / 44;
  for (int i = 0; i < MENU_COUNT; i++) {
    float cx, cy;
    menuItemCentre(i, cx, cy);
    disc(px, cx, cy, MENU_DISC + 4, BLACK);  // Gap in the orbit track.
    disc(px, cx, cy, MENU_DISC, MENU_COLOURS[i]);
    if (i == MENU_CLOCK) clockIcon(px, cx, cy, MENU_COLOURS[i], k);
    else if (i == MENU_STOPWATCH) stopwatchIcon(px, cx, cy, MENU_COLOURS[i], k);
    else if (i == MENU_TIMER) timerIcon(px, cx, cy, MENU_COLOURS[i], k);
    else if (i == MENU_SKY) skyIcon(px, cx, cy, MENU_COLOURS[i], k);
    else if (i == MENU_SATS) satelliteIcon(px, cx, cy, MENU_COLOURS[i], k);
    else factsIcon(px, cx, cy, MENU_COLOURS[i], k);
    const char* label = MENU_LABELS[i];
    // Label above the top disc, below the others.
    int ly = cy < CENTER - 10 ? int(cy - MENU_DISC - 20) : int(cy + MENU_DISC + 6);
    text(px, int(cx) - textWidth(label, 1) / 2, ly, label, TAN, 1, 2);
  }
}

inline void drawMenuLive(uint16_t* px, const State& s) {
  // Peach outline round the app you came from (live, so the cached menu
  // picture is the same whichever app that is).
  if (s.menuCurrent >= 0 && s.menuCurrent < MENU_COUNT) {
    float cx, cy;
    menuItemCentre(s.menuCurrent, cx, cy);
    annulus(px, cx, cy, MENU_DISC + 3, MENU_DISC + 7, PEACH);
  }
  char buf[8] = "--:--";
  if (s.timeValid) snprintf(buf, sizeof buf, "%02d:%02d", s.t.tm_hour, s.t.tm_min);
  textCentred(px, MENU_TIME_Y, buf, s.timeValid ? ORANGE : RED, 2, 3);
}

// ---- Stopwatch ---------------------------------------------------------------
// Same frame as the digital clock: MM:SS large, hundredths small, the current
// and last lap underneath, and two LCARS buttons below the frame.

struct Button { int x0, y0, x1, y1; };
constexpr Button SW_BUTTONS[2] = {{96, 278, 176, 304}, {184, 278, 264, 304}};
enum : int { SW_START_STOP, SW_LAP_RESET };

// Stopwatch button under a tap, or -1. The touch areas are bigger than the
// pills: everything below the frame, split down the middle.
inline int stopwatchButtonAt(int x, int y) {
  if (y < 270 || y > 330) return -1;
  if (x >= 80 && x < 180) return SW_START_STOP;
  if (x >= 180 && x < 280) return SW_LAP_RESET;
  return -1;
}

inline void drawStopwatchStatic(uint16_t* px, const State&) {
  elbow(px, 50, 84, 150, 126, ARM, BAR, ELBOW_OUTER, ELBOW_INNER, true, ORANGE);
  box(px, 154, 84, 166, 84 + BAR, LILAC);
  text(px, 172, 84, "STOPWATCH", ORANGE, 2, 3);
  box(px, 50, 178, 90, 222, LILAC);
  elbow(px, 50, 226, 150, 268, ARM, BAR, ELBOW_OUTER, ELBOW_INNER, false, ORANGE);
  box(px, 154, 268 - BAR, 184, 268, PEACH);
  box(px, 188, 268 - BAR, 262, 268, VIOLET, 0, PILL, PILL, 0);
  float colonX = 104 + 2 * 40 + 2;
  disc(px, colonX, BIG_TOP + 17, 4, PEACH);
  disc(px, colonX, BIG_TOP + 39, 4, PEACH);
}

inline void drawStopwatchLive(uint16_t* px, const State& s) {
  char buf[32];
  stopwatch::Parts p = stopwatch::split(s.swElapsedMs);
  textCentred(px, 62, s.swRunning ? "TIMING" : (s.swElapsedMs ? "HOLD" : "READY"), TAN, 1, 2);

  // State block: colour and code show running, held or ready.
  uint16_t stateColour = s.swRunning ? ICE : (s.swElapsedMs ? ((s.animMs / 500) % 2 ? PEACH : ORANGE) : VIOLET);
  box(px, 50, 130, 90, 174, stateColour);
  textRight(px, 86, 156, s.swRunning ? "RUN" : (s.swElapsedMs ? "HLD" : "RDY"), BLACK, 1, 2);

  // Codes: hours, completed laps, time of day, laps on the pill.
  snprintf(buf, sizeof buf, "H%02d", p.hours);
  textRight(px, 86, 111, buf, BLACK, 1, 2);
  snprintf(buf, sizeof buf, "L%02d", s.swLapCount % 100);
  textRight(px, 86, 204, buf, BLACK, 1, 2);
  if (s.timeValid) {
    snprintf(buf, sizeof buf, "%02d%02d", s.t.tm_hour, s.t.tm_min);
    textRight(px, 86, 230, buf, BLACK, 1, 2);
  }
  textRight(px, 254, 272 - BAR, "LAPS", BLACK, 1, 2);

  // MM:SS and hundredths (glyph outlines are cached, so this is cheap).
  char mmss[5], cc[3];
  snprintf(mmss, sizeof mmss, "%02d%02d", p.minutes, p.seconds);
  snprintf(cc, sizeof cc, "%02d", p.centis);
  for (int i = 0; i < 4; i++)
    strokeChar(px, mmss[i], 104 + i * 40 + (i >= 2 ? 16 : 0), BIG_TOP, BIG_UNIT, BIG_STROKE, ORANGE);
  for (int i = 0; i < 2; i++)
    strokeChar(px, cc[i], 282 + i * 22, BIG_TOP + 8 * BIG_UNIT - 8 * SMALL_UNIT, SMALL_UNIT, SMALL_STROKE, PEACH);

  // Current lap, then the last completed one.
  stopwatch::formatLap(buf, sizeof buf, s.swLapCount + 1, s.swLapMs);
  text(px, 104, 184, buf, LILAC, 2, 3);
  if (s.swLapCount > 0) {
    stopwatch::formatLap(buf, sizeof buf, s.swLapCount, s.swLastLapMs);
    text(px, 104, 211, buf, ICE, 2, 3);
  }

  // Buttons: START/STOP, and LAP while running or RESET while stopped.
  const Button& a = SW_BUTTONS[SW_START_STOP];
  const Button& b = SW_BUTTONS[SW_LAP_RESET];
  const float r = (a.y1 - a.y0) / 2.0f;
  box(px, a.x0, a.y0, a.x1, a.y1, s.swRunning ? RED : ICE, r, r, r, r);
  const char* left = s.swRunning ? "STOP" : "START";
  text(px, (a.x0 + a.x1) / 2 - textWidth(left, 1) / 2, a.y0 + 6, left, BLACK, 1, 2);
  uint16_t rightColour = s.swRunning ? VIOLET : (s.swElapsedMs ? PEACH : OFFLINE);
  box(px, b.x0, b.y0, b.x1, b.y1, rightColour, r, r, r, r);
  const char* right = s.swRunning ? "LAP" : "RESET";
  text(px, (b.x0 + b.x1) / 2 - textWidth(right, 1) / 2, b.y0 + 6, right, BLACK, 1, 2);
}

// ---- Countdown timer -----------------------------------------------------------
// Same frame as the stopwatch: HH:MM:SS in medium digits with HRS MIN SEC
// under them. Tap a field, then turn the knob to set it. The ring shows the
// time left and flashes red when the time is up.

constexpr float TM_TOP = 122;  // Top of the digits (they are 40 px tall).
constexpr float TM_DIGIT_X[6] = {104, 134, 178, 208, 252, 282};
constexpr int TM_FIELD_CX[3] = {129, 203, 277};  // Centre of each pair of digits.
static const char* const TM_FIELD_NAMES[3] = {"HRS", "MIN", "SEC"};

// Field (countdown::HOURS, MINUTES, SECONDS) under a tap, or -1.
inline int timerFieldAt(int x, int y) {
  if (y < 108 || y >= 196 || x < 90 || x >= 320) return -1;
  return x < 166 ? countdown::HOURS : (x < 240 ? countdown::MINUTES : countdown::SECONDS);
}

inline bool timerSetting(const State& s) { return !s.tmRunning && !s.tmFinished && !s.tmPaused; }

inline void drawTimerStatic(uint16_t* px, const State&) {
  elbow(px, 50, 84, 150, 126, ARM, BAR, ELBOW_OUTER, ELBOW_INNER, true, ORANGE);
  box(px, 154, 84, 166, 84 + BAR, LILAC);
  text(px, 172, 84, "TIMER", ORANGE, 2, 3);
  box(px, 50, 178, 90, 222, PEACH);
  elbow(px, 50, 226, 150, 268, ARM, BAR, ELBOW_OUTER, ELBOW_INNER, false, ORANGE);
  box(px, 154, 268 - BAR, 184, 268, PEACH);
  box(px, 188, 268 - BAR, 262, 268, VIOLET, 0, PILL, PILL, 0);
  constexpr float COLON_X[2] = {166, 240};
  for (float x : COLON_X) {
    disc(px, x, TM_TOP + 12, 3, PEACH);
    disc(px, x, TM_TOP + 28, 3, PEACH);
  }
}

inline void drawTimerLive(uint16_t* px, const State& s) {
  char buf[32];
  const bool blink = (s.animMs / 300) % 2;
  const bool setting = timerSetting(s);
  const char* status = s.tmFinished ? "TIME UP" : (s.tmRunning ? "COUNTING DOWN" : (s.tmPaused ? "PAUSED" : "SET TIMER"));
  textCentred(px, 62, status, s.tmFinished ? RED : TAN, 1, 2);

  // State block and codes, as on the stopwatch.
  uint16_t stateColour = s.tmFinished ? (blink ? RED : ORANGE)
                       : s.tmRunning  ? ICE
                       : s.tmPaused   ? ((s.animMs / 500) % 2 ? PEACH : ORANGE) : VIOLET;
  box(px, 50, 130, 90, 174, stateColour);
  textRight(px, 86, 156, s.tmFinished ? "END" : (s.tmRunning ? "RUN" : (s.tmPaused ? "PSE" : "SET")), BLACK, 1, 2);
  textRight(px, 86, 111, "CDT", BLACK, 1, 2);
  textRight(px, 86, 204, TM_FIELD_NAMES[s.tmField], BLACK, 1, 2);
  if (s.timeValid) {
    snprintf(buf, sizeof buf, "%02d%02d", s.t.tm_hour, s.t.tm_min);
    textRight(px, 86, 230, buf, BLACK, 1, 2);
  }
  textRight(px, 254, 272 - BAR, "KNOB", BLACK, 1, 2);

  // HH:MM:SS.
  countdown::Parts p = countdown::split(s.tmLeftMs);
  snprintf(buf, sizeof buf, "%02d%02d%02d", p.hours % 100, p.minutes, p.seconds);
  uint16_t digitColour = s.tmFinished ? (blink ? RED : ORANGE) : (s.tmPaused ? PEACH : ORANGE);
  for (int i = 0; i < 6; i++) strokeChar(px, buf[i], TM_DIGIT_X[i], TM_TOP, MID_UNIT, MID_STROKE, digitColour);

  // Field names; while setting, the one the knob changes is on an ice pill.
  for (int f = 0; f < 3; f++) {
    int cx = TM_FIELD_CX[f], w = textWidth(TM_FIELD_NAMES[f], 1);
    if (setting && f == s.tmField) {
      pill(px, cx - 21, 168, cx + 21, 186, ICE);
      text(px, cx - w / 2, 170, TM_FIELD_NAMES[f], BLACK, 1, 2);
    } else {
      text(px, cx - w / 2, 170, TM_FIELD_NAMES[f], TAN, 1, 2);
    }
  }
  if (setting) {
    text(px, 104, 203, "TAP A FIELD THEN TURN KNOB", TAN, 1, 2);
  } else {
    char set[16];
    countdown::format(set, sizeof set, s.tmSetMs);
    snprintf(buf, sizeof buf, "SET %s", set);
    text(px, 104, 199, buf, LILAC, 2, 3);
  }

  // Buttons: START / PAUSE / RESUME (DISMISS when the time is up), RESET.
  const Button& a = SW_BUTTONS[SW_START_STOP];
  const Button& b = SW_BUTTONS[SW_LAP_RESET];
  const char* left = s.tmFinished ? "DISMISS" : (s.tmRunning ? "PAUSE" : (s.tmPaused ? "RESUME" : "START"));
  uint16_t leftColour = s.tmFinished || s.tmRunning ? RED : (s.tmLeftMs > 0 ? ICE : OFFLINE);
  pill(px, a.x0, a.y0, a.x1, a.y1, leftColour);
  text(px, (a.x0 + a.x1) / 2 - textWidth(left, 1) / 2, a.y0 + 6, left, BLACK, 1, 2);
  pill(px, b.x0, b.y0, b.x1, b.y1, setting ? OFFLINE : PEACH);
  text(px, (b.x0 + b.x1) / 2 - textWidth("RESET", 1) / 2, b.y0 + 6, "RESET", BLACK, 1, 2);
}

// ---- Sky ---------------------------------------------------------------------
// A round window on the sky inside the ring: sky above the horizon, ground
// below, an orange horizon line, and a faint grid every 15 degrees (circles
// of altitude and lines of azimuth). Optionally the bright stars with their
// names, the main constellation figures with theirs, and deep-sky objects
// (nebulae, clusters, galaxies, black holes). Compass points sit on the
// horizon. The Sun, Moon (with its phase) and planets are drawn live on top.
// The view (azimuth, altitude, field of view) is set by hand: the board has
// no motion sensor.

constexpr float SKY_R = 150;  // Radius of the sky window in pixels.
constexpr uint16_t SKY_BLUE = rgb565(0x0A0A30);
constexpr uint16_t SKY_GROUND = rgb565(0x1A1208);
constexpr uint16_t SKY_GRID = rgb565(0x262652);       // 15-degree grid.
constexpr uint16_t SKY_FIGURE = rgb565(0x3A5A86);     // Constellation lines.
constexpr uint16_t SKY_FIGURE_NAME = rgb565(0x8070A8); // Constellation names.
constexpr float GRID_STEP = 15 * sky::DEG;
constexpr float INV_GRID_STEP = 1 / GRID_STEP;
constexpr float MERIDIAN_TOP = 80 * sky::DEG;   // Azimuth lines stop short of the zenith...
constexpr float MERIDIAN_FADE = 6 * sky::DEG;   // ...fading out over this.

static const char* const SKY_NAMES[SKY_BODIES] = {"SUN", "MOON", "MERCURY", "VENUS", "MARS",
                                                  "JUPITER", "SATURN", "URANUS", "NEPTUNE"};
static const uint16_t SKY_COLOURS[SKY_BODIES] = {
    rgb565(0xFFCC33), rgb565(0xDDDDEE), rgb565(0xAAAAAA), rgb565(0xFFEEBB), rgb565(0xFF6644),
    TAN, rgb565(0xEEDD99), ICE, VIOLET};
// Each body is drawn as its picture from SkySprites.h (made from
// images/sky/*.png). SKY_MARKER is the smallest half-width of the picture in
// pixels; SPRITE_DISC is the body's radius as a fraction of that half-width
// (Saturn's rings and the Sun's glow take up the rest).
constexpr float SKY_MARKER[SKY_BODIES] = {8, 7.5f, 4.5f, 5, 4.5f, 6.5f, 10, 5, 5};
constexpr float SPRITE_DISC[SKY_BODIES] = {12 / 16.0f, 15 / 16.0f, 14 / 16.0f, 14 / 16.0f, 14 / 16.0f,
                                           15 / 16.0f, 7 / 16.0f, 14 / 16.0f, 14 / 16.0f};
constexpr float SUN_MOON_RADIUS_DEG = 0.26f;  // Both are about half a degree across.

// Readout and buttons over the top and bottom of the window.
constexpr Button SKY_TOP_PILL = {118, 38, 242, 59};       // AZ / ALT; tap: whole sky.
constexpr Button SKY_BOTTOM_PILL = {92, 290, 150, 311};   // Field of view.
constexpr Button SKY_STARS_BUTTON = {154, 290, 206, 311}; // Stars on / off.
constexpr Button SKY_MENU_BUTTON = {210, 290, 268, 311};  // Back to the menu.
enum : int { SKY_RESET, SKY_STARS, SKY_MENU };

// Button under a tap (touch areas larger than the pills), or -1.
inline int skyButtonAt(int x, int y) {
  if (y >= 26 && y < 66 && x >= 110 && x < 250) return SKY_RESET;
  if (y >= 280 && y < 336) {
    if (x >= 152 && x < 208) return SKY_STARS;
    if (x >= 208 && x < 284) return SKY_MENU;
  }
  return -1;
}

// Optional timing of the sky layer's stages, for the sketch's debug report:
// set profileClock to a microsecond clock to fill skyProfileUs.
inline uint32_t (*profileClock)() = nullptr;
inline uint32_t skyProfileUs[4] = {};  // Grid, pixels, stars, readouts.
inline void profileMark(int stage, uint32_t& since) {
  if (!profileClock) return;
  uint32_t now = profileClock();
  skyProfileUs[stage] = now - since;
  since = now;
}

inline sky::View skyView(const State& s) { return sky::View(s.skyAz, s.skyAlt, s.skyFov, SKY_R); }

inline bool skyStarsShown(const State& s) { return s.skyStars && s.skyStarsValid; }

// 30-bit fingerprint of everything in the cached sky layer: the view, the
// STARS button, and (with stars on) the star positions' update count.
inline uint32_t skyKey(const State& s) {
  uint32_t parts[4] = {uint32_t(lroundf(s.skyAz * 10)), uint32_t(lroundf((s.skyAlt + 90) * 10)),
                       uint32_t(lroundf(s.skyFov * 100)) * 2 + (s.skyStars ? 1u : 0u),
                       skyStarsShown(s) ? s.skyGeneration + 1 : 0u};
  uint32_t h = 2166136261u;
  for (uint32_t p : parts) h = (h ^ p) * 16777619u;
  return (h ^ (h >> 30)) & 0x3FFFFFFFu;
}

__attribute__((always_inline)) inline float clamp01(float a) { return a < 0 ? 0 : (a > 1 ? 1 : a); }

// 1 / sqrt(x) for x > 0 using only multiplies: the ESP32-S3's square root and
// divide are slow, and the sky layer needs several per cell. Three Newton
// steps give full float precision for our purposes.
inline float invSqrt(float x) {
  uint32_t i;
  float y;
  __builtin_memcpy(&i, &x, sizeof i);  // Inlined even when builtins are off.
  i = 0x5F3759DFu - (i >> 1);
  __builtin_memcpy(&y, &i, sizeof y);
  const float h = 0.5f * x;
  y *= 1.5f - h * y * y;
  y *= 1.5f - h * y * y;
  y *= 1.5f - h * y * y;
  return y;
}

struct Rect { int x0, y0, x1, y1; };
inline bool overlaps(const Rect& a, const Rect& b) {
  return a.x0 < b.x1 && b.x0 < a.x1 && a.y0 < b.y1 && b.y0 < a.y1;
}
inline bool insideWindow(const Rect& r, float margin) {
  float lim = SKY_R - margin;
  return length(r.x0 - CENTER, r.y0 - CENTER) <= lim && length(r.x1 - CENTER, r.y0 - CENTER) <= lim &&
         length(r.x0 - CENTER, r.y1 - CENTER) <= lim && length(r.x1 - CENTER, r.y1 - CENTER) <= lim;
}

// floor(x) for |x| well inside the int range, without a library call.
inline int floorInt(float x) {
  int i = int(x);
  return i - (float(i) > x ? 1 : 0);
}
template <typename T> inline T minOf(T a, T b) { return a < b ? a : b; }
template <typename T> inline T maxOf(T a, T b) { return a > b ? a : b; }

// Is any multiple of step (given as 1 / step) within [lo, hi]? With kMin/kMax
// limits on which.
inline bool multipleIn(float lo, float hi, float invStep, int kMin, int kMax) {
  int k0 = -floorInt(-lo * invStep), k1 = floorInt(hi * invStep);
  if (k0 < kMin) k0 = kMin;
  if (k1 > kMax) k1 = kMax;
  return k0 <= k1;
}

// A star's colour from its B-V index: blue-white, white, yellow, orange.
inline uint16_t starColour(int bv50) {
  float bv = bv50 / 50.0f;
  if (bv < 0.3f) return blend(rgb565(0xBBCCFF), rgb565(0xFFFFFF), clamp01((bv + 0.3f) / 0.6f));
  if (bv < 1.0f) return blend(rgb565(0xFFFFFF), rgb565(0xFFEEBB), (bv - 0.3f) / 0.7f);
  return blend(rgb565(0xFFEEBB), rgb565(0xFFBB88), clamp01((bv - 1.0f) / 0.8f));
}

// Star direction (J2000) turned into east, north, up with the matrix from
// the sketch (rows east, north, up).
inline sky::V3 starENU(const float* m, int16_t x, int16_t y, int16_t z) {
  const float k = 1.0f / sky_stars::SCALE;
  float a = x * k, b = y * k, c = z * k;
  return {m[0] * a + m[1] * b + m[2] * c, m[3] * a + m[4] * b + m[5] * c, m[6] * a + m[7] * b + m[8] * c};
}

// Clip the segment p..q (screen offsets from the centre) to the circle of
// radius r. False if none of it is inside.
inline bool clipToCircle(float& px0, float& py0, float& px1, float& py1, float r) {
  float dx = px1 - px0, dy = py1 - py0;
  float a = dx * dx + dy * dy, b = 2 * (px0 * dx + py0 * dy), c = px0 * px0 + py0 * py0 - r * r;
  if (a < 1e-6f) return c <= 0;
  float disc2 = b * b - 4 * a * c;
  if (disc2 <= 0) return false;
  float root = sqrtf(disc2);
  float t0 = (-b - root) / (2 * a), t1 = (-b + root) / (2 * a);
  if (t0 < 0) t0 = 0;
  if (t1 > 1) t1 = 1;
  if (t0 >= t1) return false;
  float x0 = px0 + dx * t0, y0 = py0 + dy * t0;
  px1 = px0 + dx * t1; py1 = py0 + dy * t1;
  px0 = x0; py0 = y0;
  return true;
}

// A thin anti-aliased line (flat ends), stepping along its longer axis and
// shading the two or three pixels across it: much cheaper than capsule() for
// the many short constellation lines.
inline void thinLine(uint16_t* px, float x0, float y0, float x1, float y1, float width, uint16_t colour) {
  float dx = x1 - x0, dy = y1 - y0;
  const bool steep = fabsf(dy) > fabsf(dx);
  if (steep) {
    float t = x0; x0 = y0; y0 = t;
    t = x1; x1 = y1; y1 = t;
    t = dx; dx = dy; dy = t;
  }
  if (dx < 0) {
    float t = x0; x0 = x1; x1 = t;
    t = y0; y0 = y1; y1 = t;
    dx = -dx; dy = -dy;
  }
  if (dx < 1e-3f) return;
  const float slope = dy * sky::fastRecip(dx);
  const float across = dx * invSqrt(dx * dx + dy * dy);  // Vertical offset to distance.
  const float reach = width * 0.5f + 0.5f;
  for (int u = floorInt(x0 + 0.5f), uEnd = floorInt(x1 - 0.5f); u <= uEnd; u++) {
    const float c = y0 + (u + 0.5f - x0) * slope;
    const int v0 = floorInt(c - 0.5f);
    for (int v = v0 - 1; v <= v0 + 2; v++) {
      const float a = reach - fabsf(v + 0.5f - c) * across;
      if (a <= 0) continue;
      const int X = steep ? v : u, Y = steep ? u : v;
      if (X < 0 || Y < 0 || X >= SIZE || Y >= SIZE) continue;
      paint(px[Y * SIZE + X], colour, a);
    }
  }
}

// A small anti-aliased disc (a star), without library square roots.
inline void starDisc(uint16_t* px, float cx, float cy, float r, uint16_t colour) {
  const int x0 = maxOf(floorInt(cx - r - 0.5f), 0), x1 = minOf(floorInt(cx + r + 0.5f), SIZE - 1);
  const int y0 = maxOf(floorInt(cy - r - 0.5f), 0), y1 = minOf(floorInt(cy + r + 0.5f), SIZE - 1);
  const float outer2 = (r + 0.5f) * (r + 0.5f);
  for (int y = y0; y <= y1; y++) {
    const float dy = y + 0.5f - cy;
    for (int x = x0; x <= x1; x++) {
      const float dx = x + 0.5f - cx, d2 = dx * dx + dy * dy;
      if (d2 >= outer2) continue;
      const float d = d2 > 1e-6f ? d2 * invSqrt(d2) : 0;
      paint(px[y * SIZE + x], colour, r + 0.5f - d);
    }
  }
}

// ---- Deep-sky objects and names ----
// What is shown depends on the zoom (t: 0 for the whole sky, 1 fully zoomed
// in): fainter objects, then their names, appear as you zoom in. Black holes
// are always marked.
enum DeepKind : uint8_t { GALAXY, OPEN_CLUSTER, GLOBULAR, NEBULA, PLANETARY, BLACK_HOLE };
static const uint16_t DEEP_COLOURS[6] = {LILAC, TAN, rgb565(0xFFB070), rgb565(0x66CCAA), rgb565(0x66CCAA), ORANGE};
constexpr uint16_t SKY_STAR_NAME = rgb565(0x9FB4D8);
constexpr int SKY_MAX_NAMES = 256;  // Labels and markers kept clear of, per frame.

inline float skyZoomT(float fov) { return clamp01(sky::zoomFraction(fov)); }
inline float deepMagLimit(float t) { return 5.0f + 13.0f * t; }    // Objects drawn.
inline float deepNameLimit(float t) { return 1.0f + 14.0f * t; }   // Objects named.
inline float starNameLimit(float t) { return -2.0f + 10.0f * t; }  // Stars named.
inline bool deepShown(const sky_stars::Deep& d, float t) {
  return d.kind == BLACK_HOLE ? t >= 0.15f : d.mag10 * 0.1f <= deepMagLimit(t);  // Black holes once zoomed a little.
}

// Marker radius in pixels: the object's true size when that is bigger.
inline float deepRadius(const sky_stars::Deep& d, float radiansPerPixel) {
  static const float MIN_R[6] = {5.5f, 4.5f, 4.5f, 4.5f, 3.5f, 3.5f};
  float r = d.size10 * (0.05f / 60) * sky::DEG / radiansPerPixel;  // Half the size.
  return minOf(maxOf(r, MIN_R[d.kind]), 80.0f);
}

// A circle outline.
inline void ringLine(uint16_t* px, float cx, float cy, float r, float width, uint16_t colour) {
  fillSdf(px, int(cx - r - 2), int(cy - r - 2), int(cx + r + 2), int(cy + r + 2), colour,
          [=](float x, float y) { return fabsf(length(x - cx, y - cy) - r) - width * 0.5f; });
}
// An ellipse outline (a across, b down), from the first-order distance.
inline void ellipseLine(uint16_t* px, float cx, float cy, float a, float b, float width, uint16_t colour) {
  const float ia2 = 1 / (a * a), ib2 = 1 / (b * b);
  fillSdf(px, int(cx - a - 2), int(cy - b - 2), int(cx + a + 2), int(cy + b + 2), colour, [=](float x, float y) {
    float dx = x - cx, dy = y - cy, f = dx * dx * ia2 + dy * dy * ib2 - 1;
    float g = 2 * length(dx * ia2, dy * ib2);
    return fabsf(g > 1e-6f ? f / g : -b) - width * 0.5f;
  });
}

// A deep-sky marker, in the usual star-chart shapes: galaxy ellipse, dotted
// open cluster, crossed globular cluster, nebula square, planetary nebula
// ring with ticks, and a black hole with its accretion disc.
inline void deepMarker(uint16_t* px, int kind, float cx, float cy, float r, uint16_t c) {
  switch (kind) {
    case GALAXY: ellipseLine(px, cx, cy, r, r * 0.5f, 1.2f, c); break;
    case OPEN_CLUSTER: {
      int n = minOf(maxOf(int(r * 0.9f), 8), 48);
      for (int i = 0; i < n; i++) {
        float a = i * (360 * sky::DEG / n);
        starDisc(px, cx + r * cosf(a), cy + r * sinf(a), 0.65f, c);
      }
      break;
    }
    case GLOBULAR:
      ringLine(px, cx, cy, r, 1.2f, c);
      thinLine(px, cx - r, cy, cx + r, cy, 1.0f, c);
      thinLine(px, cx, cy - r, cx, cy + r, 1.0f, c);
      break;
    case NEBULA:
      fillSdf(px, int(cx - r - 2), int(cy - r - 2), int(cx + r + 2), int(cy + r + 2), c, [=](float x, float y) {
        return fabsf(sdRoundBox(x, y, cx - r, cy - r, cx + r, cy + r, 1.5f, 1.5f, 1.5f, 1.5f)) - 0.6f;
      });
      break;
    case PLANETARY:
      ringLine(px, cx, cy, r, 1.2f, c);
      thinLine(px, cx + r, cy, cx + r + 3, cy, 1.0f, c);
      thinLine(px, cx - r - 3, cy, cx - r, cy, 1.0f, c);
      thinLine(px, cx, cy + r, cx, cy + r + 3, 1.0f, c);
      thinLine(px, cx, cy - r - 3, cx, cy - r, 1.0f, c);
      break;
    default:  // Black hole.
      ellipseLine(px, cx, cy, r * 2.2f, r * 0.55f, 1.0f, blend(BLACK, PEACH, 0.8f));
      disc(px, cx, cy, r, BLACK);
      ringLine(px, cx, cy, r, 1.3f, c);
      break;
  }
}

// Places a label beside a point (right, left, above, then below), clear of
// labels already placed and inside the window. False if it does not fit.
// gapX and gapY are the marker's half-width and half-height; if no place
// that close is free, places a little further out are tried.
inline bool placeLabel(uint16_t* px, float x, float y, float gapX, float gapY, const char* name, uint16_t colour,
                       Rect* names, int& nNames) {
  if (nNames >= SKY_MAX_NAMES) return false;
  const int w = textWidth(name, 1), X = int(CENTER + x), Y = int(CENTER + y);
  Rect options[8];
  for (int k = 0; k < 2; k++) {
    const int gx = int(gapX + 0.5f) + k * 12, gy = int(gapY + 0.5f) + k * 12;
    options[k * 4 + 0] = {X + gx + 2, Y - 7, X + gx + 2 + w, Y + 7};
    options[k * 4 + 1] = {X - gx - 2 - w, Y - 7, X - gx - 2, Y + 7};
    options[k * 4 + 2] = {X - w / 2, Y - gy - 15, X - w / 2 + w, Y - gy - 1};
    options[k * 4 + 3] = {X - w / 2, Y + gy + 1, X - w / 2 + w, Y + gy + 15};
  }
  for (const Rect& r : options) {
    if (!insideWindow(r, 3)) continue;
    const Rect spaced = {r.x0 - 3, r.y0, r.x1 + 3, r.y1};  // A space between neighbours.
    bool clear = true;
    for (int j = 0; j < nNames && clear; j++) clear = !overlaps(spaced, names[j]);
    if (!clear) continue;
    text(px, r.x0, r.y0, name, colour, 1, 2);
    names[nNames++] = r;
    return true;
  }
  return false;
}

// Stars, constellation figures, deep-sky objects and their names.
inline void drawStarsAndFigures(uint16_t* px, const State& s, const sky::View& v, Rect* names, int& nNames) {
  using namespace sky_stars;
  const float* m = s.skyMatrix;
  const float halfFov = v.halfFov;
  const float lineReach = fminf(3.0f, halfFov + 0.6f);  // Lines may leave the window.
  // Figures: project each line end once.
  static float vx[VERTEX_COUNT], vy[VERTEX_COUNT];
  static bool vOk[VERTEX_COUNT], vUp[VERTEX_COUNT];
  for (int i = 0; i < VERTEX_COUNT; i++) {
    sky::V3 e = starENU(m, VERTICES[i].x, VERTICES[i].y, VERTICES[i].z);
    vOk[i] = v.projectVector(e, vx[i], vy[i], lineReach);
    vUp[i] = e.z > 0;
  }
  const uint16_t figureLow = blend(SKY_GROUND, SKY_FIGURE, 0.45f);
  for (int i = 0; i < SEGMENT_COUNT; i++) {
    int a = SEGMENTS[i][0], b = SEGMENTS[i][1];
    if (!vOk[a] || !vOk[b]) continue;
    float x0 = vx[a], y0 = vy[a], x1 = vx[b], y1 = vy[b];
    if (!clipToCircle(x0, y0, x1, y1, SKY_R - 1.5f)) continue;
    thinLine(px, CENTER + x0, CENTER + y0, CENTER + x1, CENTER + y1, 1.3f,
            vUp[a] || vUp[b] ? SKY_FIGURE : figureLow);
  }
  // Stars, faintest first so bright ones sit on top. Brighter stars are
  // bigger and less dimmed.
  const float edgeCos = cosf(halfFov);
  const int obstaclesFrom = nNames;  // Bright stars and markers go here; labels after.
  for (int i = STAR_COUNT - 1; i >= 0; i--) {
    const Star& st = STARS[i];
    sky::V3 e = starENU(m, st.x, st.y, st.z);
    if (e.dot(v.centre) < edgeCos) continue;  // Quick reject: outside the view.
    float x, y;
    if (!v.projectVector(e, x, y, halfFov)) continue;
    float mag = st.mag20 / 20.0f;
    float r = fminf(2.6f, fmaxf(0.7f, 2.3f - 0.36f * mag));
    if (length(x, y) > SKY_R - r - 0.5f) continue;
    uint16_t c = blend(SKY_BLUE, starColour(st.bv50), clamp01(1.15f - 0.13f * mag));
    if (e.z < 0) c = blend(SKY_GROUND, c, 0.4f);
    starDisc(px, CENTER + x, CENTER + y, r, c);
    // Bright stars are kept clear of labels (leaving room for the labels).
    if (mag <= 3.0f && nNames < SKY_MAX_NAMES - 96) {
      const int X = int(CENTER + x), Y = int(CENTER + y), k = int(r + 1);
      names[nNames++] = {X - k, Y - k, X + k + 1, Y + k + 1};
    }
  }
  // Deep-sky markers, faintest first; dimmed below the horizon.
  const float t = skyZoomT(s.skyFov), rpp = v.radiansPerPixel();
  static float dx[DEEP_COUNT], dy[DEEP_COUNT], dr[DEEP_COUNT];  // Static: off the loop task's stack.
  static bool dOk[DEEP_COUNT], dUp[DEEP_COUNT];
  for (int i = DEEP_COUNT - 1; i >= 0; i--) {
    const Deep& d = DEEP[i];
    dOk[i] = false;
    if (!deepShown(d, t)) continue;
    sky::V3 e = starENU(m, d.x, d.y, d.z);
    if (e.dot(v.centre) < edgeCos || !v.projectVector(e, dx[i], dy[i], halfFov)) continue;
    dr[i] = deepRadius(d, rpp);
    if (length(dx[i], dy[i]) > SKY_R - minOf(dr[i], 10.0f) - 3) continue;
    // Marker extent: galaxies are flattened, black holes have a wide disc.
    const float hw = dr[i] * (d.kind == BLACK_HOLE ? 2.2f : 1.0f) + 1;
    const float hh = dr[i] * (d.kind == GALAXY ? 0.5f : 1.0f) + 1;
    const int X = int(CENTER + dx[i]), Y = int(CENTER + dy[i]);
    const Rect box = {X - int(hw), Y - int(hh), X + int(hw) + 1, Y + int(hh) + 1};
    if (overlaps(box, names[0]) || overlaps(box, names[1])) continue;  // Under the pills.
    // Large markers are clipped by drawing only those well inside the window.
    if (length(dx[i], dy[i]) + hw > SKY_R - 1) continue;
    dOk[i] = true;
    dUp[i] = e.z > 0;
    uint16_t c = DEEP_COLOURS[d.kind];
    if (!dUp[i]) c = blend(SKY_GROUND, c, 0.45f);
    deepMarker(px, d.kind, CENTER + dx[i], CENTER + dy[i], dr[i], c);
    if (dr[i] <= 14 && nNames < SKY_MAX_NAMES - 72) names[nNames++] = box;  // Kept clear of labels.
  }

  const int obstaclesTo = nNames;

  // Names, most important first: bright stars, deep-sky objects, then the
  // constellations, each where it fits.
  const float starLimit = starNameLimit(t);
  for (int i = 0; i < STAR_NAME_COUNT && STARS[STAR_NAMES[i].star].mag20 * 0.05f <= starLimit; i++) {
    const Star& st = STARS[STAR_NAMES[i].star];
    sky::V3 e = starENU(m, st.x, st.y, st.z);
    float x, y;
    if (e.dot(v.centre) < edgeCos || !v.projectVector(e, x, y, halfFov)) continue;
    uint16_t c = e.z < 0 ? blend(SKY_GROUND, SKY_STAR_NAME, 0.55f) : SKY_STAR_NAME;
    placeLabel(px, x, y, 3, 3, STAR_NAMES[i].name, c, names, nNames);
  }
  const float deepLimit = deepNameLimit(t);
  for (int i = 0; i < DEEP_COUNT; i++) {
    if (!dOk[i] || DEEP[i].mag10 * 0.1f > deepLimit) continue;
    uint16_t c = blend(SKY_BLUE, DEEP_COLOURS[DEEP[i].kind], 0.8f);
    if (!dUp[i]) c = blend(SKY_GROUND, c, 0.55f);
    const int kind = DEEP[i].kind;
    placeLabel(px, dx[i], dy[i], dr[i] * (kind == BLACK_HOLE ? 2.2f : 1.0f) + 1,
               dr[i] * (kind == GALAXY ? 0.5f : 1.0f) + 1, DEEP[i].name, c, names, nNames);
  }
  // Constellation names above the horizon, centred on the figure.
  for (int i = 0; i < FIGURE_COUNT && nNames < SKY_MAX_NAMES; i++) {
    const Figure& f = FIGURES[i];
    sky::V3 e = starENU(m, f.x, f.y, f.z);
    float x, y;
    if (e.z < 0.02f || !v.projectVector(e, x, y, halfFov)) continue;
    int w = textWidth(f.name, 1);
    Rect r = {int(CENTER + x) - w / 2, int(CENTER + y) - 7, int(CENTER + x) - w / 2 + w, int(CENTER + y) + 7};
    if (!insideWindow(r, 3)) continue;
    // Clear of other labels; over stars and markers is fine (it is centred
    // on the figure, among its stars).
    bool clear = true;
    for (int j = 0; j < nNames && clear; j++)
      clear = (j >= obstaclesFrom && j < obstaclesTo) || !overlaps(r, names[j]);
    if (!clear) continue;
    text(px, r.x0, r.y0, f.name, SKY_FIGURE_NAME, 1, 2);
    names[nNames++] = r;
  }
}

// The named star or deep-sky object drawn nearest a tap (within 14 pixels),
// for centring on it: its name and direction, or nullptr.
inline const char* skyObjectAt(const State& s, int px, int py, float& az, float& alt) {
  using namespace sky_stars;
  if (!skyStarsShown(s)) return nullptr;
  const sky::View v = skyView(s);
  const float t = skyZoomT(s.skyFov), rpp = v.radiansPerPixel();
  const float tx = px + 0.5f - CENTER, ty = py + 0.5f - CENTER;
  const char* best = nullptr;
  float bestD = 14;
  sky::V3 bestE = {};
  auto consider = [&](const char* name, sky::V3 e, float reach) {
    float x, y;
    if (!v.projectVector(e, x, y, v.halfFov) || length(x, y) > SKY_R) return;
    float d = length(x - tx, y - ty) - reach;
    if (d < bestD) { bestD = d; best = name; bestE = e; }
  };
  for (int i = 0; i < DEEP_COUNT; i++) {
    if (!deepShown(DEEP[i], t)) continue;
    // Within a large object's outline counts as on it.
    float r = deepRadius(DEEP[i], rpp);
    consider(DEEP[i].name, starENU(s.skyMatrix, DEEP[i].x, DEEP[i].y, DEEP[i].z), r > 14 ? r - 14 : 0);
  }
  for (int i = 0; i < STAR_NAME_COUNT; i++) {
    const Star& st = STARS[STAR_NAMES[i].star];
    consider(STAR_NAMES[i].name, starENU(s.skyMatrix, st.x, st.y, st.z), 0);
  }
  if (!best) return nullptr;
  alt = asinf(fmaxf(-1, fminf(1, bestE.z))) / sky::DEG;
  az = sky::wrapAzimuth(sky::fastAtan2(bestE.x, bestE.y) / sky::DEG);
  return best;
}

// Compiled for speed: Arduino builds for size by default, and this loop runs
// over every pixel of the window whenever the view moves.
__attribute__((optimize("O2"))) inline void drawSkyStatic(uint16_t* px, const State& s) {
  uint32_t mark = profileClock ? profileClock() : 0;
  const sky::View v = skyView(s);
  const float rpp = v.radiansPerPixel();
  // Altitude and azimuth are smooth across the window (away from the
  // zenith), so they are worked out exactly on a grid every G pixels and
  // interpolated between. The grid needs cos and sin of the angle from the
  // view centre, looked up every eighth of a pixel.
  constexpr int G = 4, STEPS = 8;
  constexpr int LO = int(CENTER - SKY_R) - 1, HI = int(CENTER + SKY_R) + 1;
  constexpr int GN = (HI - LO) / G + 2;  // Grid points per side.
  constexpr float GRID_REACH = SKY_R + 2 * G;
  constexpr int LUT = int(GRID_REACH * 1.5f + 2) * STEPS + 1;
  static float lutC[LUT], lutS[LUT], gAlt[GN][GN], gAz[GN][GN];
  // Filled by rotating one step at a time (two calls to cosf/sinf instead of
  // thousands, which are slow on the ESP32), re-anchored every 64 entries so
  // rounding cannot build up.
  const float stepAngle = rpp / STEPS, cs = cosf(stepAngle), sn = sinf(stepAngle);
  for (int i = 0; i < LUT; i++) {
    if (i % 64 == 0) {
      lutC[i] = cosf(i * stepAngle);
      lutS[i] = sinf(i * stepAngle);
    } else {
      lutC[i] = lutC[i - 1] * cs - lutS[i - 1] * sn;
      lutS[i] = lutS[i - 1] * cs + lutC[i - 1] * sn;
    }
  }
  const sky::V3 C = v.centre, R = v.right, U = v.up;
  for (int j = 0; j < GN; j++) {
    float dy = LO + j * G + 0.5f - CENTER;
    for (int i = 0; i < GN; i++) {
      float dx = LO + i * G + 0.5f - CENTER, r2 = dx * dx + dy * dy;
      if (r2 > GRID_REACH * GRID_REACH * 2) { gAlt[j][i] = gAz[j][i] = 0; continue; }  // Never used.
      float inv = invSqrt(r2), rho = r2 * inv;
      int k = int(rho * STEPS + 0.5f);
      if (k >= LUT) k = LUT - 1;
      float c = lutC[k], w = inv * lutS[k];
      float ex = C.x * c + (R.x * dx - U.x * dy) * w;
      float ny = C.y * c + (R.y * dx - U.y * dy) * w;
      float uz = C.z * c + (R.z * dx - U.z * dy) * w;
      float h2 = ex * ex + ny * ny;
      gAlt[j][i] = sky::fastAtan2(uz, h2 * invSqrt(h2 > 1e-20f ? h2 : 1e-20f));
      gAz[j][i] = sky::fastAtan2(ex, ny);
    }
  }
  profileMark(0, mark);

  constexpr float INNER2 = (SKY_R - 0.5f) * (SKY_R - 0.5f);  // Fully inside the edge.
  constexpr float OUTER2 = (SKY_R + 0.5f) * (SKY_R + 0.5f);
  constexpr float HALF_TURN = 3.14159265f;
  const uint16_t skyPx = panelOrder(SKY_BLUE), groundPx = panelOrder(SKY_GROUND);
  // A band of G rows at a time (one row of grid cells), and in it one block
  // of G x G pixels at a time. Values in a block lie between its four corner
  // values, so one test per block says what it can touch: a block clear of
  // the horizon, the edge and every grid line is filled without per-pixel work.
  for (int j = 0; LO + j * G <= HI; j++) {
    const int y0 = LO + j * G;
    // Each row's columns touched by the window, and those fully inside its
    // anti-aliased edge (pixel centre within SKY_R - 0.5 of the centre).
    int xs[G], xe[G], fullFrom[G], fullTo[G];
    float dy2s[G];
    int bandXs = SIZE, bandXe = -1;
    for (int r = 0; r < G; r++) {
      const int y = y0 + r;
      const float dy = y + 0.5f - CENTER, dy2 = dy * dy;
      dy2s[r] = dy2;
      xs[r] = fullFrom[r] = SIZE;
      xe[r] = fullTo[r] = -1;
      if (y > HI || dy2 >= OUTER2) continue;
      float outerHalf = sqrtf(OUTER2 - dy2);
      xs[r] = maxOf(int(floorf(CENTER - outerHalf)), LO);
      xe[r] = minOf(int(ceilf(CENTER + outerHalf)), HI);
      if (dy2 < INNER2) {
        float innerHalf = sqrtf(INNER2 - dy2);
        int from = int(ceilf(CENTER - innerHalf - 0.5f)), to = int(floorf(CENTER + innerHalf - 0.5f));
        while (from <= to && (from + 0.5f - CENTER) * (from + 0.5f - CENTER) + dy2 > INNER2) from++;
        while (to >= from && (to + 0.5f - CENTER) * (to + 0.5f - CENTER) + dy2 > INNER2) to--;
        fullFrom[r] = from;
        fullTo[r] = to;
      }
      bandXs = minOf(bandXs, xs[r]);
      bandXe = maxOf(bandXe, xe[r]);
    }
    if (bandXs > bandXe) continue;
    const float *a0 = gAlt[j], *a1 = gAlt[j + 1], *z0 = gAz[j], *z1 = gAz[j + 1];
    for (int i = (bandXs - LO) / G; i <= (bandXe - LO) / G; i++) {
      const int cx0 = LO + i * G;
      // Azimuth corners, unwrapped next to the first so a block never spans
      // the jump from +180 to -180 degrees.
      const float ref = z0[i];
      auto unwrap = [ref](float a) {
        return a - ref > HALF_TURN ? a - 2 * HALF_TURN : (a - ref < -HALF_TURN ? a + 2 * HALF_TURN : a);
      };
      const float a00 = a0[i], a10 = a0[i + 1], a01 = a1[i], a11 = a1[i + 1];
      const float z00 = ref, z10 = unwrap(z0[i + 1]), z01 = unwrap(z1[i]), z11 = unwrap(z1[i + 1]);
      // Change per pixel, across and down; its size sets line widths.
      const float altGx = ((a10 - a00) + (a11 - a01)) * (0.5f / G), altGy = ((a01 - a00) + (a11 - a10)) * (0.5f / G);
      const float azGx = ((z10 - z00) + (z11 - z01)) * (0.5f / G), azGy = ((z01 - z00) + (z11 - z10)) * (0.5f / G);
      const float gA2 = altGx * altGx + altGy * altGy, gZ2 = azGx * azGx + azGy * azGy;
      const float invGA = invSqrt(gA2 > 1e-14f ? gA2 : 1e-14f), invGZ = invSqrt(gZ2 > 1e-14f ? gZ2 : 1e-14f);
      const float gA = gA2 * invGA, gZ = gZ2 * invGZ;
      const float aMin = minOf(minOf(a00, a10), minOf(a01, a11)), aMax = maxOf(maxOf(a00, a10), maxOf(a01, a11));
      const float zMin = minOf(minOf(z00, z10), minOf(z01, z11)), zMax = maxOf(maxOf(z00, z10), maxOf(z01, z11));
      // What this block's pixels can touch (each test errs on the side of
      // yes): the horizon, an altitude ring, an azimuth line.
      const bool nearHorizon = aMin < 1.5f * gA && aMax > -1.5f * gA;
      const bool nearRing = aMax > 0 && multipleIn(aMin - gA, aMax + gA, INV_GRID_STEP, 1, 5);
      const bool nearMeridian =
          aMax > 0 && aMin < MERIDIAN_TOP && multipleIn(zMin - gZ, zMax + gZ, INV_GRID_STEP, -1000, 1000);
      if (!nearHorizon && !nearRing && !nearMeridian) {
        bool inside = true;
        for (int r = 0; r < G && inside; r++) inside = cx0 >= fullFrom[r] && cx0 + G - 1 <= fullTo[r];
        if (inside) {  // Plain sky or plain ground (no grid below the horizon).
          const uint16_t fill = aMin > 0 ? skyPx : groundPx;
          for (int r = 0; r < G; r++) {
            uint16_t* row = px + (y0 + r) * SIZE + cx0;
            for (int k = 0; k < G; k++) row[k] = fill;
          }
          continue;
        }
      }
      const uint16_t plain = aMin > 0 ? SKY_BLUE : SKY_GROUND;  // When clear of the horizon.
      for (int r = 0; r < G; r++) {
        if (xs[r] > xe[r] || cx0 + G - 1 < xs[r] || cx0 > xe[r]) continue;
        // Along this row each value changes linearly.
        const float fy = float(r) * (1.0f / G);
        const float altL = a00 + (a01 - a00) * fy, altR = a10 + (a11 - a10) * fy;
        const float azL = z00 + (z01 - z00) * fy, azR = z10 + (z11 - z10) * fy;
        const float rowAltGx = (altR - altL) * (1.0f / G), rowAzGx = (azR - azL) * (1.0f / G);
        uint16_t* row = px + (y0 + r) * SIZE;
        for (int k = 0; k < G; k++) {
          const int x = cx0 + k;
          if (x < xs[r] || x > xe[r]) continue;
          float edge = 1.0f;
          if (x < fullFrom[r] || x > fullTo[r]) {
            float dx = x + 0.5f - CENTER, r2 = dx * dx + dy2s[r];
            if (r2 >= OUTER2) continue;
            edge = clamp01(SKY_R + 0.5f - sqrtf(r2));
            if (edge <= 0) continue;
          }
          const float alt = altL + rowAltGx * k;
          const float d = alt * invGA;  // Pixels above the horizon (negative below).
          uint16_t c = nearHorizon ? blend(SKY_GROUND, SKY_BLUE, clamp01(0.5f + d)) : plain;
          if (alt > 0) {
            if (nearRing) {
              int ring = floorInt(alt * INV_GRID_STEP + 0.5f);
              ring = ring < 1 ? 1 : (ring > 5 ? 5 : ring);
              c = blend(c, SKY_GRID, clamp01(1.0f - fabsf(alt - ring * GRID_STEP) * invGA));
            }
            if (nearMeridian && alt < MERIDIAN_TOP) {
              const float az = azL + rowAzGx * k;
              float fade = clamp01((MERIDIAN_TOP - alt) * (1.0f / MERIDIAN_FADE));
              float line = float(floorInt(az * INV_GRID_STEP + 0.5f)) * GRID_STEP;
              c = blend(c, SKY_GRID, clamp01(1.0f - fabsf(az - line) * invGZ) * fade);
            }
          }
          if (nearHorizon) c = blend(c, ORANGE, clamp01(1.5f - fabsf(d)));  // Horizon, 2 px wide.
          row[x] = panelOrder(edge < 1 ? blend(BLACK, c, edge) : c);
        }
      }
    }
  }  profileMark(1, mark);

  // Places taken (pills, centre cross, bright stars, deep-sky markers and
  // labels), so labels do not overprint them or each other.
  static Rect names[SKY_MAX_NAMES];  // Static: off the loop task's stack.
  int nNames = 0;
  names[nNames++] = {SKY_TOP_PILL.x0, SKY_TOP_PILL.y0, SKY_TOP_PILL.x1, SKY_TOP_PILL.y1};
  names[nNames++] = {SKY_BOTTOM_PILL.x0, SKY_BOTTOM_PILL.y0, SKY_MENU_BUTTON.x1, SKY_MENU_BUTTON.y1};
  names[nNames++] = {166, 166, 195, 195};  // Centre cross.
  if (skyStarsShown(s)) drawStarsAndFigures(px, s, v, names, nNames);

  // Compass points: a tick on the horizon, the label just above it (higher
  // still if the readout pills would cover it).
  static const char* const COMPASS[8] = {"N", "NE", "E", "SE", "S", "SW", "W", "NW"};
  for (int i = 0; i < 8; i++) {
    float hx, hy;
    if (v.project(i * 45.0f, 0, hx, hy) && length(hx, hy) <= SKY_R - 2.5f)
      disc(px, CENTER + hx, CENTER + hy, 2.5f, ORANGE);
    bool cardinal = i % 2 == 0;
    int sx = cardinal ? 2 : 1, w = textWidth(COMPASS[i], sx);
    // Clear of the pills always, and of other labels where possible.
    Rect fallback = {0, 0, 0, 0};
    bool placed = false;
    for (int liftPx = 15; liftPx <= 48 && !placed; liftPx += 11) {
      float lx, ly;
      if (!v.project(i * 45.0f, liftPx * rpp / sky::DEG, lx, ly) || length(lx, ly) > SKY_R - 10) break;
      Rect r = {int(CENTER + lx) - w / 2, int(CENTER + ly) - 7, int(CENTER + lx) - w / 2 + w, int(CENTER + ly) + 7};
      if (overlaps(r, names[0]) || overlaps(r, names[1])) continue;
      if (fallback.x1 == 0) fallback = r;
      bool clear = true;
      for (int j = 3; j < nNames && clear; j++) clear = !overlaps(r, names[j]);
      if (!clear) continue;
      text(px, r.x0, r.y0, COMPASS[i], cardinal ? ORANGE : TAN, sx, 2);
      placed = true;
    }
    if (!placed && fallback.x1 != 0) text(px, fallback.x0, fallback.y0, COMPASS[i], cardinal ? ORANGE : TAN, sx, 2);
  }
  profileMark(2, mark);

  // Centre cross.
  box(px, 166, 179, 174, 181, PEACH);
  box(px, 186, 179, 194, 181, PEACH);
  box(px, 179, 166, 181, 174, PEACH);
  box(px, 179, 186, 181, 194, PEACH);

  // Readouts and buttons.
  char buf[24];
  const Button& t = SKY_TOP_PILL;
  pill(px, t.x0, t.y0, t.x1, t.y1, VIOLET);
  snprintf(buf, sizeof buf, "AZ %d ALT %d", int(lroundf(s.skyAz)) % 360, int(lroundf(s.skyAlt)));
  textCentred(px, t.y0 + 4, buf, BLACK, 1, 2);
  auto labelled = [&](const Button& b, uint16_t colour, const char* label) {
    pill(px, b.x0, b.y0, b.x1, b.y1, colour);
    text(px, (b.x0 + b.x1) / 2 - textWidth(label, 1) / 2, b.y0 + 4, label, BLACK, 1, 2);
  };
  if (s.skyFov < 9.95f) snprintf(buf, sizeof buf, "FOV %.1f", s.skyFov);
  else snprintf(buf, sizeof buf, "FOV %d", int(lroundf(s.skyFov)));
  labelled(SKY_BOTTOM_PILL, ORANGE, buf);
  labelled(SKY_STARS_BUTTON, s.skyStars ? ICE : OFFLINE, "STARS");
  labelled(SKY_MENU_BUTTON, LILAC, "MENU");
  profileMark(3, mark);
}

// Marker radius for a body: the Sun and Moon grow to their true size when
// zoomed in far enough.
inline float skyMarkerRadius(int body, float radiansPerPixel) {
  float r = SKY_MARKER[body];
  if (body <= 1) r = fmaxf(r, SUN_MOON_RADIUS_DEG * sky::DEG / radiansPerPixel / SPRITE_DISC[body]);
  return r;
}

// Moon phase, for shading its picture: the lit side faces (ux, uy) on screen;
// cosElong is the cosine of the Sun-Moon angle (1 = new, -1 = full).
struct MoonPhase { float ux, uy, cosElong; };

// Draw a body's picture centred on (cx, cy), r pixels to each side, clipped to
// the sky window. Each screen pixel averages the picture's pixels under it,
// so small sizes stay smooth. Below the horizon (dim) it is faded into the
// ground; the Moon's unlit part is darkened.
inline void drawSkySprite(uint16_t* px, int body, float cx, float cy, float r, bool dim,
                          const MoonPhase* phase) {
  constexpr int S = sky_sprites::SIZE;
  const uint16_t* rgb = sky_sprites::RGB[body];
  const uint8_t* alpha = sky_sprites::ALPHA[body];
  const float left = cx - r, top = cy - r, scale = S / (2 * r);  // Picture pixels per screen pixel.
  const float discR = r * SPRITE_DISC[body];
  int x0 = int(floorf(left)), y0 = int(floorf(top)), x1 = int(ceilf(cx + r)), y1 = int(ceilf(cy + r));
  if (x0 < 0) x0 = 0;
  if (y0 < 0) y0 = 0;
  if (x1 > SIZE) x1 = SIZE;
  if (y1 > SIZE) y1 = SIZE;
  // Picture pixels whose centres fall in [a, b), or the nearest one.
  auto span = [&](float a, float b, int& lo, int& hi) {
    lo = int(ceilf(a - 0.5f));
    hi = int(ceilf(b - 0.5f)) - 1;
    if (hi < lo) lo = hi = int(floorf((a + b) / 2));
    if (lo < 0) lo = 0;
    if (hi > S - 1) hi = S - 1;
  };
  for (int Y = y0; Y < y1; Y++) {
    int ty0, ty1;
    span((Y - top) * scale, (Y + 1 - top) * scale, ty0, ty1);
    for (int X = x0; X < x1; X++) {
      float edge = clamp01(SKY_R + 0.5f - length(X + 0.5f - CENTER, Y + 0.5f - CENTER));
      if (edge <= 0) continue;
      int tx0, tx1;
      span((X - left) * scale, (X + 1 - left) * scale, tx0, tx1);
      uint32_t sumA = 0, sumR = 0, sumG = 0, sumB = 0, n = 0;
      for (int ty = ty0; ty <= ty1; ty++)
        for (int tx = tx0; tx <= tx1; tx++) {
          uint32_t a = alpha[ty * S + tx], c = rgb[ty * S + tx];
          sumA += a;
          sumR += ((c >> 11) & 31) * a;
          sumG += ((c >> 5) & 63) * a;
          sumB += (c & 31) * a;
          n++;
        }
      if (!sumA) continue;
      uint16_t colour = uint16_t((sumR / sumA) << 11 | (sumG / sumA) << 5 | (sumB / sumA));
      if (phase) {
        float dx = X + 0.5f - cx, dy = Y + 0.5f - cy;
        float u = (dx * phase->ux + dy * phase->uy) / discR, w = (dy * phase->ux - dx * phase->uy) / discR;
        float term = (phase->cosElong * sqrtf(fmaxf(0.0f, 1 - w * w)) - u) * discR;
        colour = blend(blend(SKY_BLUE, colour, 0.22f), colour, clamp01(0.5f - term));
      }
      if (dim) colour = blend(SKY_GROUND, colour, 0.5f);
      int q = int(float(sumA) / n * edge + 0.5f);  // Coverage, 0..32.
      if (q > 0) paintQ(px[Y * SIZE + X], colour, q > 32 ? 32 : q);
    }
  }
}

// Body under a tap (nearest within reach), or -1.
inline int skyBodyAt(const State& s, int x, int y) {
  if (!s.skyValid) return -1;
  sky::View v = skyView(s);
  int best = -1;
  float bestD = 1e9f;
  for (int i = 0; i < SKY_BODIES; i++) {
    float bx, by;
    if (!v.project(s.skyBodyAz[i], s.skyBodyAlt[i], bx, by)) continue;
    float d = length(x + 0.5f - (CENTER + bx), y + 0.5f - (CENTER + by));
    if (d <= skyMarkerRadius(i, v.radiansPerPixel()) + 16 && d < bestD) {
      bestD = d;
      best = i;
    }
  }
  return best;
}

// Sky direction under a screen point, or false outside the window.
inline bool skyPointAt(const State& s, int x, int y, float& az, float& alt) {
  return skyView(s).unproject(x + 0.5f - CENTER, y + 0.5f - CENTER, az, alt);
}

// keepClear: places (such as captions) that body labels must not cover.
inline void drawSkyLive(uint16_t* px, const State& s, const Rect* keepClear = nullptr, int nKeepClear = 0) {
  if (!s.skyValid) {
    textCentred(px, 122, "AWAITING", RED, 2, 3);
    textCentred(px, 210, "TIME SIGNAL", RED, 2, 3);
    return;
  }
  const sky::View v = skyView(s);
  const float rpp = v.radiansPerPixel();
  float bx[SKY_BODIES], by[SKY_BODIES], br[SKY_BODIES];
  bool shown[SKY_BODIES];
  Rect placed[SKY_BODIES * 2 + 6];
  int nPlaced = 0;
  for (int i = 0; i < nKeepClear && i < 4; i++) placed[nPlaced++] = keepClear[i];
  const Button& tp = SKY_TOP_PILL;
  placed[nPlaced++] = {tp.x0, tp.y0, tp.x1, tp.y1};
  placed[nPlaced++] = {SKY_BOTTOM_PILL.x0, SKY_BOTTOM_PILL.y0, SKY_MENU_BUTTON.x1, SKY_MENU_BUTTON.y1};

  // Lit side of the Moon: towards the Sun, as seen on screen.
  sky::V3 sun = sky::direction(s.skyBodyAz[0], s.skyBodyAlt[0]);
  sky::V3 moon = sky::direction(s.skyBodyAz[1], s.skyBodyAlt[1]);
  float cosElong = sun.dot(moon);
  sky::V3 toSun = sun + moon * -cosElong;
  float ux = toSun.dot(v.right), uy = -toSun.dot(v.up), ul = length(ux, uy);
  if (ul > 1e-6f) { ux /= ul; uy /= ul; } else { ux = 1; uy = 0; }
  const MoonPhase phase = {ux, uy, cosElong};

  // Planets first, so the Sun and Moon are drawn on top.
  for (int i = SKY_BODIES - 1; i >= 0; i--) {
    shown[i] = v.project(s.skyBodyAz[i], s.skyBodyAlt[i], bx[i], by[i]);
    if (!shown[i]) continue;
    bx[i] += CENTER;
    by[i] += CENTER;
    br[i] = skyMarkerRadius(i, rpp);
    const float x = bx[i], y = by[i], r = br[i];
    drawSkySprite(px, i, x, y, r, s.skyBodyAlt[i] < 0, i == 1 ? &phase : nullptr);
    placed[nPlaced++] = {int(x - r), int(y - r), int(x + r) + 1, int(y + r) + 1};
  }

  // Labels: right of the marker if there is room, else left, below or above.
  for (int i = 0; i < SKY_BODIES; i++) {
    if (!shown[i]) continue;
    const char* name = SKY_NAMES[i];
    int w = textWidth(name, 1), h = 14;
    int x = int(bx[i]), y = int(by[i]), r = int(br[i] + 0.5f);
    Rect options[4] = {{x + r + 4, y - 7, x + r + 4 + w, y + 7},
                       {x - r - 4 - w, y - 7, x - r - 4, y + 7},
                       {x - w / 2, y + r + 3, x - w / 2 + w, y + r + 3 + h},
                       {x - w / 2, y - r - 3 - h, x - w / 2 + w, y - r - 3}};
    for (const Rect& o : options) {
      bool inside = length(o.x0 - CENTER, o.y0 - CENTER) <= SKY_R - 2 &&
                    length(o.x1 - CENTER, o.y0 - CENTER) <= SKY_R - 2 &&
                    length(o.x0 - CENTER, o.y1 - CENTER) <= SKY_R - 2 &&
                    length(o.x1 - CENTER, o.y1 - CENTER) <= SKY_R - 2;
      if (!inside) continue;
      bool clear = true;
      for (int j = 0; j < nPlaced && clear; j++) clear = !overlaps(o, placed[j]);
      if (!clear) continue;
      uint16_t colour = s.skyBodyAlt[i] < 0 ? blend(SKY_GROUND, SKY_COLOURS[i], 0.6f) : SKY_COLOURS[i];
      // A sky-coloured backing keeps the name readable over constellation
      // names and lines underneath.
      const uint16_t back = panelOrder(SKY_BLUE);
      for (int yy = o.y0 - 1; yy < o.y1; yy++)
        for (int xx = o.x0 - 2; xx < o.x1 + 1; xx++)
          if (xx >= 0 && yy >= 0 && xx < SIZE && yy < SIZE) px[yy * SIZE + xx] = back;
      text(px, o.x0, o.y0, name, colour, 1, 2);
      placed[nPlaced++] = o;
      break;
    }
  }
}

// ---- Starlink satellites ------------------------------------------------------
// The sky screen's window (grid, compass, optional stars, Sun, Moon and
// planets) with every Starlink above the horizon drawn as a dot: pale yellow
// in sunlight, dim blue in the Earth's shadow. Sunlit ones are the ones you
// might see by eye, around dusk and dawn. Tap one to track it: the view
// follows it, and its name, elevation and range show at the top.

constexpr uint16_t SAT_LIT = rgb565(0xFFF0B0);
constexpr uint16_t SAT_SHADOW = rgb565(0x4D6FA8);
constexpr float SAT_DOT = 1.6f;   // Dot radius in pixels.
constexpr int SAT_TAP_PX = 14;    // A tap this close picks a satellite.

// Calls visit(index, record, look, x, y, inWindow) for every satellite above
// the horizon (x, y are screen pixels when inWindow). Returns how many.
template <typename F>
inline int forEachSatellite(const State& s, const sky::View& v, F visit) {
  if (!s.satStore || !s.satStore->records) return 0;
  const sat::Store& st = *s.satStore;
  const sat::Frame f(s.satUtc, s.obsLat, s.obsLon, s.obsHeight, s.satSunValid ? s.satSun : nullptr);
  const int n = st.count;
  int up = 0;
  for (int i = 0; i < n; i++) {
    sat::Record r;
    if (!sat::readRecord(st.records[i], r)) continue;
    sat::Look l;
    if (!sat::look(r, f, true, l)) continue;
    up++;
    float x = 0, y = 0;
    bool in = v.projectVector({l.e, l.n, l.u}, x, y, v.halfFov + 1e-4f) && length(x, y) <= SKY_R - 2;
    visit(i, r, l, CENTER + x, CENTER + y, in);
  }
  return up;
}

// The satellite under a tap (nearest within SAT_TAP_PX), or 0.
inline uint32_t satAt(const State& s, int px, int py, int* index = nullptr) {
  const sky::View v = skyView(s);
  uint32_t best = 0;
  float bestD = SAT_TAP_PX;
  forEachSatellite(s, v, [&](int i, const sat::Record& r, const sat::Look&, float x, float y, bool in) {
    float d = length(px + 0.5f - x, py + 0.5f - y);
    if (in && d < bestD) {
      bestD = d;
      best = r.id;
      if (index) *index = i;
    }
  });
  return best;
}

// Where the tracked satellite is now (above the horizon or not), or false.
inline bool satSelectedLook(const State& s, sat::Look& l, int* index = nullptr) {
  if (!s.satSelected || !s.satStore || !s.satStore->records) return false;
  int i = sat::findId(*s.satStore, s.satSelected, s.satSelectedIndex);
  sat::Record r;
  if (i < 0 || !sat::readRecord(s.satStore->records[i], r)) return false;
  const sat::Frame f(s.satUtc, s.obsLat, s.obsLon, s.obsHeight, s.satSunValid ? s.satSun : nullptr);
  if (!sat::look(r, f, false, l)) return false;
  if (index) *index = i;
  return true;
}

// One line of text centred at y, on a sky-coloured backing so it reads over
// whatever is underneath. Returns the place it takes.
constexpr int SAT_COUNT_Y = 252, SAT_INFO_Y = 66;  // Caption rows.
inline Rect captionRect(int y, const char* line) {
  int w = textWidth(line, 1), x = int(CENTER) - w / 2;
  return {x - 3, y - 2, x + w + 3, y + 15};
}
inline void skyCaption(uint16_t* px, int y, const char* line, uint16_t colour) {
  Rect r = captionRect(y, line);
  box(px, r.x0, r.y0, r.x1, r.y1, SKY_BLUE);
  text(px, r.x0 + 3, y, line, colour, 1, 2);
}

inline void drawSatsLive(uint16_t* px, const State& s) {
  if (!s.skyValid) {
    drawSkyLive(px, s);  // "AWAITING TIME SIGNAL".
    return;
  }
  const sky::View v = skyView(s);
  int lit = 0;
  const uint16_t litPx = SAT_LIT, darkPx = SAT_SHADOW;
  int up = forEachSatellite(s, v, [&](int, const sat::Record&, const sat::Look& l, float x, float y, bool in) {
    if (l.lit) lit++;
    if (in) disc(px, x, y, SAT_DOT, l.lit ? litPx : darkPx);
  });

  // Captions: the count (or the catalogue's state) near the bottom, and for
  // the tracked satellite its elevation, range and lighting near the top.
  char count[40], info[40] = "";
  uint16_t countColour = TAN;
  if (!s.satStore || s.satStore->count == 0 || s.satStatus[0]) {
    snprintf(count, sizeof count, "%s", s.satStatus[0] ? s.satStatus : "NO STARLINK DATA");
    countColour = ORANGE;
  } else {
    snprintf(count, sizeof count, "%d UP  %d SUNLIT", up, lit);
  }
  sat::Look l{};
  int index = -1;
  const bool tracked = s.satSelected && satSelectedLook(s, l, &index);
  if (tracked) {
    float elev = asinf(fmaxf(-1, fminf(1, l.u))) / sky::DEG;
    snprintf(info, sizeof info, "EL %d  %d KM  %s", int(lroundf(elev)), int(lroundf(l.range)),
             elev < 0 ? "BELOW HORIZON" : (l.lit ? "SUNLIT" : "IN SHADOW"));
  }
  Rect captions[2] = {captionRect(SAT_COUNT_Y, count), captionRect(SAT_INFO_Y, info)};
  drawSkyLive(px, s, captions, info[0] ? 2 : 1);  // Sun, Moon and planets over the dots.
  skyCaption(px, SAT_COUNT_Y, count, countColour);
  if (!s.satSelected) return;

  // The tracked satellite: its name in the top pill and a ring round it.
  const Button& t = SKY_TOP_PILL;
  pill(px, t.x0, t.y0, t.x1, t.y1, PEACH);
  if (!tracked) {
    textCentred(px, t.y0 + 4, "SIGNAL LOST", BLACK, 1, 2);
    return;
  }
  char name[sat::NAME_LEN + 1];
  memcpy(name, s.satStore->names[index], sat::NAME_LEN);
  name[sat::NAME_LEN] = 0;
  textCentred(px, t.y0 + 4, name, BLACK, 1, 2);
  skyCaption(px, SAT_INFO_Y, info, ICE);
  float x, y;
  if (v.projectVector({l.e, l.n, l.u}, x, y, v.halfFov) && length(x, y) <= SKY_R - 8)
    annulus(px, CENTER + x, CENTER + y, 5, 7, PEACH);
}

// ---- Star Trek facts ------------------------------------------------------------
// A title, the fact number, the fact word-wrapped to the round screen, and
// NEXT and MENU buttons where the stopwatch has its buttons.

constexpr int FACT_TOP = 94, FACT_BOTTOM = 268;  // Text area (rows).
constexpr float FACT_RADIUS = 150;               // Text stays inside this circle.
constexpr int FACT_MAX_LINES = 12;
enum : int { FACT_NEXT, FACT_MENU };

struct FactLayout {
  int sx = 1, sy = 2, lineH = 0, y0 = 0, lines = 0;
  int start[FACT_MAX_LINES] = {}, len[FACT_MAX_LINES] = {};
};

// Characters that fit on a line whose pixel rows run from y0 to y1.
inline int factLineChars(int y0, int y1, int sx) {
  float dy = fmaxf(fabsf(y0 - CENTER), fabsf(y1 - CENTER));
  if (dy >= FACT_RADIUS) return 0;
  float w = 2 * sqrtf(FACT_RADIUS * FACT_RADIUS - dy * dy) - 16;  // 8 px margin each side.
  return int((w + sx) / (6 * sx));
}

// Word-wraps text in letters sx by sy, as few lines as possible, centred in
// the text area. False if it does not fit.
inline bool layoutFact(const char* t, int sx, int sy, FactLayout& L) {
  L.sx = sx;
  L.sy = sy;
  L.lineH = 7 * sy + (sy >= 3 ? 6 : 5);
  const int len = int(strlen(t)), glyphH = 7 * sy;
  for (int n = 1; n <= FACT_MAX_LINES; n++) {
    const int total = n * L.lineH - (L.lineH - glyphH);
    if (total > FACT_BOTTOM - FACT_TOP) return false;
    const int y0 = (FACT_TOP + FACT_BOTTOM) / 2 - total / 2;
    int pos = 0, line = 0;
    bool ok = true;
    while (ok) {
      while (pos < len && t[pos] == ' ') pos++;
      if (pos >= len) break;
      if (line == n) { ok = false; break; }
      const int y = y0 + line * L.lineH, cap = factLineChars(y, y + glyphH, sx);
      int end = -1;  // End of the last word that fits.
      for (int i = pos;; i++) {
        if (t[i] == ' ' || t[i] == 0) {
          if (i - pos > cap) break;
          end = i;
          if (t[i] == 0) break;
        }
      }
      if (end < 0) { ok = false; break; }  // A word longer than the line.
      L.start[line] = pos;
      L.len[line] = end - pos;
      line++;
      pos = end;
    }
    if (ok) {
      L.lines = line;
      L.y0 = y0;
      return true;
    }
  }
  return false;
}

// Largest lettering the fact fits in: wide, then tall, then small.
inline bool layoutFactBest(const char* t, FactLayout& L) {
  return layoutFact(t, 2, 3, L) || layoutFact(t, 1, 3, L) || layoutFact(t, 1, 2, L);
}

inline int factButtonAt(int x, int y) {
  int b = stopwatchButtonAt(x, y);  // Same places as the stopwatch buttons.
  return b == SW_START_STOP ? FACT_NEXT : (b == SW_LAP_RESET ? FACT_MENU : -1);
}

inline void drawFactsStatic(uint16_t* px, const State& s) {
  const int index = ((s.factIndex % facts::COUNT) + facts::COUNT) % facts::COUNT;
  box(px, 104, 42, 256, 42 + BAR, VIOLET, PILL, PILL, PILL, PILL);
  textCentred(px, 46, "STAR TREK FACTS", BLACK, 1, 2);
  char buf[32];
  snprintf(buf, sizeof buf, "RECORD %d OF %d", index + 1, facts::COUNT);
  textCentred(px, 70, buf, TAN, 1, 2);
  const char* fact = facts::TEXT[index];
  FactLayout L;
  if (layoutFactBest(fact, L)) {
    for (int i = 0; i < L.lines; i++) {
      char line[64];
      int n = L.len[i] < 63 ? L.len[i] : 63;
      for (int k = 0; k < n; k++) {
        char c = fact[L.start[i] + k];
        line[k] = c >= 'a' && c <= 'z' ? char(c - 32) : c;
      }
      line[n] = 0;
      textCentred(px, L.y0 + i * L.lineH, line, i == 0 ? ORANGE : PEACH, L.sx, L.sy);
    }
  }
  auto button = [&](const Button& b, uint16_t colour, const char* label) {
    box(px, b.x0, b.y0, b.x1, b.y1, colour, PILL, PILL, PILL, PILL);
    text(px, (b.x0 + b.x1) / 2 - textWidth(label, 1) / 2, b.y0 + 6, label, BLACK, 1, 2);
  };
  button(SW_BUTTONS[0], ORANGE, "NEXT");
  button(SW_BUTTONS[1], LILAC, "MENU");
}

inline void drawStatic(uint16_t* px, const State& s) {
  switch (s.view) {
    case View::Digital: drawDigitalStatic(px, s); break;
    case View::Analogue: drawAnalogueStatic(px, s); break;
    case View::Menu: drawMenuStatic(px, s); break;
    case View::Stopwatch: drawStopwatchStatic(px, s); break;
    case View::Sky: drawSkyStatic(px, s); break;
    case View::Timer: drawTimerStatic(px, s); break;
    case View::Sats: drawSkyStatic(px, s); break;
    case View::Facts: drawFactsStatic(px, s); break;
  }
}
inline void drawLive(uint16_t* px, const State& s) {
  switch (s.view) {
    case View::Digital: drawDigitalLive(px, s); break;
    case View::Analogue: drawAnalogueLive(px, s); break;
    case View::Menu: drawMenuLive(px, s); break;
    case View::Stopwatch: drawStopwatchLive(px, s); break;
    case View::Sky: drawSkyLive(px, s); break;
    case View::Timer: drawTimerLive(px, s); break;
    case View::Sats: drawSatsLive(px, s); break;
    case View::Facts: break;  // All in the static layer.
  }
}

// Reference renderer: draws everything from scratch. Simple but slow on the
// ESP32 (curves and digits cost thousands of square roots per frame).
inline void drawFace(uint16_t* px, const State& s) {
  for (int i = 0; i < SIZE * SIZE; i++) px[i] = BLACK;
  secondsRing(px, s);
  drawStatic(px, s);
  drawLive(px, s);
}

// Fast renderer used by the watch. Produces exactly the same pixels as
// drawFace (tests.cpp checks this) but keeps a cached static layer for each
// face and the ring geometry, so a typical frame is a memory copy plus small
// live drawings.
class Renderer {
 public:
  // alloc lets the ESP32 put the large buffers in PSRAM.
  bool begin(void* (*alloc)(size_t)) {
    int count = 0;
    forEachRingPixel([&](int, int, int) { count++; });
    ring_ = static_cast<uint32_t*>(alloc(sizeof(uint32_t) * count));
    if (!ring_) return false;
    for (auto& b : base_) {
      b = static_cast<uint16_t*>(alloc(sizeof(uint16_t) * SIZE * SIZE));
      if (!b) return false;
    }
    ringCount_ = 0;
    // Pack index (18 bits), segment (6 bits) and coverage (0..32, 6 bits).
    forEachRingPixel([&](int index, int seg, int q) {
      ring_[ringCount_++] = uint32_t(index) | uint32_t(seg) << 18 | uint32_t(q) << 24;
    });
    // Build every digit outline now, so no frame stalls on a new digit later.
    for (const char* c = "0123456789-"; *c; c++) {
      glyphCoverage(*c, BIG_UNIT, BIG_STROKE);      // HH:MM
      glyphCoverage(*c, SMALL_UNIT, SMALL_STROKE);  // Seconds
      glyphCoverage(*c, MID_UNIT, MID_STROKE);      // Timer
    }
    return true;
  }

  void draw(uint16_t* px, const State& s) {
    int f = int(s.view);
    // The digital static layer holds HH:MM, so it changes once a minute.
    // The analogue, menu and stopwatch layers never change.
    uint32_t key = panelByteSwap ? 2u : 0u;
    if (s.view == View::Digital) {
      key |= s.timeValid ? 1u : 0u;
      if (s.timeValid) key |= uint32_t(s.t.tm_hour * 60 + s.t.tm_min + 1) << 2;
    }
    // The sky layer holds the window, horizon, compass and readouts, so it
    // changes whenever the view is turned or zoomed.
    if (s.view == View::Sky || s.view == View::Sats) key |= skyKey(s) << 2;
    if (s.view == View::Facts) key |= uint32_t(s.factIndex & 0xFFFF) << 2;
    if (!valid_[f] || key != key_[f]) {
      for (int i = 0; i < SIZE * SIZE; i++) base_[f][i] = BLACK;
      drawStatic(base_[f], s);
      key_[f] = key;
      valid_[f] = true;
      rebuilds_++;
    }
    memcpy(px, base_[f], sizeof(uint16_t) * SIZE * SIZE);
    uint16_t colours[60];
    for (int i = 0; i < 60; i++) colours[i] = ringColour(s, i);
    // The ring never overlaps the static layer, so it sits on black.
    for (int i = 0; i < ringCount_; i++) {
      uint32_t e = ring_[i];
      px[e & 0x3FFFF] = panelOrder(blendQ(BLACK, colours[(e >> 18) & 63], int(e >> 24)));
    }
    drawLive(px, s);
  }

  uint32_t rebuilds() const { return rebuilds_; }

 private:
  uint32_t* ring_ = nullptr;
  uint16_t* base_[VIEW_COUNT] = {};
  int ringCount_ = 0;
  bool valid_[VIEW_COUNT] = {};
  uint32_t key_[VIEW_COUNT] = {}, rebuilds_ = 0;
};

// ---- Slide transition ------------------------------------------------------

// Direction the picture moves, following the finger.
enum class Slide : uint8_t { Left, Right, Up, Down };

// One frame of a slide: the old face moves offset pixels in dir and the new
// face fills the space behind it. Pure copying, so it is fast.
inline void composeSlide(uint16_t* dst, const uint16_t* from, const uint16_t* to, Slide dir, int offset) {
  if (offset < 0) offset = 0;
  if (offset > SIZE) offset = SIZE;
  const size_t px = sizeof(uint16_t);
  int keep = SIZE - offset;
  switch (dir) {
    case Slide::Left:  // Old face exits left, new face enters from the right.
      for (int y = 0; y < SIZE; y++) {
        memcpy(dst + y * SIZE, from + y * SIZE + offset, keep * px);
        memcpy(dst + y * SIZE + keep, to + y * SIZE, offset * px);
      }
      break;
    case Slide::Right:
      for (int y = 0; y < SIZE; y++) {
        memcpy(dst + y * SIZE, to + y * SIZE + keep, offset * px);
        memcpy(dst + y * SIZE + offset, from + y * SIZE, keep * px);
      }
      break;
    case Slide::Up:  // Whole rows are contiguous, so two block copies.
      memcpy(dst, from + offset * SIZE, size_t(keep) * SIZE * px);
      memcpy(dst + keep * SIZE, to, size_t(offset) * SIZE * px);
      break;
    case Slide::Down:
      memcpy(dst, to + keep * SIZE, size_t(offset) * SIZE * px);
      memcpy(dst + offset * SIZE, from, size_t(keep) * SIZE * px);
      break;
  }
}

// Ease-out cubic: fast start, gentle stop. t and result are 0..1.
inline float slideEase(float t) {
  if (t <= 0) return 0;
  if (t >= 1) return 1;
  float u = 1 - t;
  return 1 - u * u * u;
}

}  // namespace face
