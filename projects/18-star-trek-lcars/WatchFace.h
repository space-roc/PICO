#pragma once
#include <math.h>
#include <stdint.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <time.h>
#include "Chrono.h"
#include "LcarsStyle.h"
#include "TinyFont.h"

// LCARS pocket-watch face. Pure drawing code with no Arduino dependency:
// the sketch fills in a State, and tests.cpp renders the same face on a PC.
namespace face {
using namespace lcars;
constexpr int SIZE = 412;
constexpr float CENTER = 206.0f;

enum class Source : uint8_t { None, Usb, Ntp };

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
  bool analogue = false;  // Which face to draw (tap the screen to switch).
};

// ---- Pixels and blending -------------------------------------------------

// Blend two RGB565 colours; alpha 0..1 is quantised to 32 steps.
// q is the foreground coverage in 32nds (0..32).
inline uint16_t blendQ(uint16_t bg, uint16_t fg, int q) {
  uint32_t a = uint32_t(q);
  uint32_t b = (bg | (uint32_t(bg) << 16)) & 0x07E0F81F;
  uint32_t f = (fg | (uint32_t(fg) << 16)) & 0x07E0F81F;
  uint32_t r = ((f * a + b * (32 - a)) >> 5) & 0x07E0F81F;
  return uint16_t(r | (r >> 16));
}
inline uint16_t blend(uint16_t bg, uint16_t fg, float alpha) {
  if (alpha >= 1) return fg;
  if (alpha <= 0) return bg;
  return blendQ(bg, fg, int(alpha * 32 + 0.5f));
}

// The panel wants each RGB565 pixel with its bytes swapped. When this is set,
// every write stores swapped pixels, so frames go straight to the display
// without a separate 340 KB swap pass. Colours in code stay normal RGB565.
inline bool panelByteSwap = false;
inline uint16_t panelOrder(uint16_t c) {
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
  c.q = static_cast<uint8_t*>(malloc(size_t(c.w) * c.h));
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
  int second = s.timeValid ? s.t.tm_sec : -1;
  uint16_t colour = seg % 5 == 0 ? RING_MARK : RING_DIM;
  if (s.analogue && second >= 0) {
    // Static minute track: quarters orange, other hours lilac.
    if (seg % 15 == 0) colour = ORANGE;
    else if (seg % 5 == 0) colour = LILAC;
  } else if (second >= 0) {
    if (seg < second) colour = ORANGE;
    else if (seg == second) colour = PEACH;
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
  elbow(px, 56, 100, 176, 150, ARM, BAR, ELBOW_OUTER, ELBOW_INNER, true, ORANGE);
  box(px, 180, 100, 204, 100 + BAR, LILAC);
  text(px, 212, 100, "CHRONOMETER", ORANGE, 2, 3);
  box(px, 56, 154, 100, 204, VIOLET);
  // Bottom row: elbow, peach block, violet pill.
  elbow(px, 56, 262, 176, 312, ARM, BAR, ELBOW_OUTER, ELBOW_INNER, false, ORANGE);
  box(px, 180, 312 - BAR, 214, 312, PEACH);
  box(px, 218, 312 - BAR, 300, 312, VIOLET, 0, PILL, PILL, 0);

  // Large time.
  const float unit = 8, stroke = 8, top = 132, left = 118, advance = 46;
  char hhmm[5] = {'-', '-', '-', '-', 0};
  if (s.timeValid) snprintf(hhmm, sizeof hhmm, "%02d%02d", t.tm_hour, t.tm_min);
  uint16_t digitColour = s.timeValid ? ORANGE : RED;
  for (int i = 0; i < 4; i++) {
    float x = left + i * advance + (i >= 2 ? 18 : 0);
    strokeChar(px, hhmm[i], x, top, unit, stroke, digitColour);
  }
  float colonX = left + 2 * advance + 2;
  disc(px, colonX, top + 20, 4.5f, PEACH);
  disc(px, colonX, top + 44, 4.5f, PEACH);
}

inline void drawDigitalLive(uint16_t* px, const State& s) {
  const tm& t = s.t;
  int year = t.tm_year + 1900;
  char buf[32];
  textCentred(px, 78, s.utc ? "UNIVERSAL TIME" : "LOCAL TIME", TAN, 1, 2);
  box(px, 56, 208, 100, 258, linkColour(s));

  // Black codes on the blocks (right-aligned, LCARS style).
  if (s.timeValid) {
    snprintf(buf, sizeof buf, "%03d", t.tm_yday + 1);
    textRight(px, 96, 134, buf, BLACK, 1, 2);
    snprintf(buf, sizeof buf, "W%02d", chrono_util::isoWeek(year, t.tm_yday, t.tm_wday));
    textRight(px, 96, 266, buf, BLACK, 1, 2);
    snprintf(buf, sizeof buf, "%04d", year);
    textRight(px, 288, 316 - BAR, buf, BLACK, 1, 2);
  }
  textRight(px, 96, 186, s.zone, BLACK, 1, 2);
  textRight(px, 96, 240, sourceCode(s), BLACK, 1, 2);

  char ss[3] = {'-', '-', 0};
  if (s.timeValid) snprintf(ss, sizeof ss, "%02d", t.tm_sec);
  for (int i = 0; i < 2; i++)
    strokeChar(px, ss[i], 326 + i * 22, 132 + 32, 4, 4.5f, s.timeValid ? PEACH : RED);

  // Date and stardate.
  if (s.timeValid) {
    snprintf(buf, sizeof buf, "%s %02d %s", DAYS[t.tm_wday % 7], t.tm_mday, MONTHS[t.tm_mon % 12]);
    text(px, 118, 220, buf, LILAC, 2, 3);
    formatStardateLine(buf, sizeof buf, t);
    text(px, 118, 250, buf, ICE, 2, 3);
  } else {
    text(px, 118, 220, "AWAITING", RED, 2, 3);
    text(px, 118, 250, "TIME SIGNAL", RED, 2, 3);
  }
  // Status line under the frame.
  textCentred(px, 322, s.status, s.statusColour, 1, 2);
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

inline void drawAnalogueStatic(uint16_t* px, const State&) {
  // Inner band of curved LCARS bars, with gaps for 12, 3, 6 and 9.
  static const Arc arcs[] = {
      {14, 50, ORANGE, true, false},  {53, 76, PEACH, false, true},
      {104, 140, LILAC, true, false}, {143, 166, VIOLET, false, true},
      {194, 230, ORANGE, true, false}, {233, 256, TAN, false, true},
      {284, 320, VIOLET, true, false}, {323, 346, LILAC, false, true}};
  arcBars(px, 156, 172, arcs, 8);
  const float numeralRadius = 164;
  strokeNumber(px, "12", CENTER, CENTER - numeralRadius, 3, 3.5f, ORANGE);
  strokeNumber(px, "3", CENTER + numeralRadius, CENTER, 3, 3.5f, ORANGE);
  strokeNumber(px, "6", CENTER, CENTER + numeralRadius, 3, 3.5f, ORANGE);
  strokeNumber(px, "9", CENTER - numeralRadius, CENTER, 3, 3.5f, ORANGE);
}

inline void drawAnalogueLive(uint16_t* px, const State& s) {
  const tm& t = s.t;
  char buf[32];
  // Zone pill at the top, link pill at the bottom, black codes inside.
  box(px, 176, 86, 236, 86 + BAR, VIOLET, PILL, PILL, PILL, PILL);
  textCentred(px, 90, s.zone, BLACK, 1, 2);
  box(px, 176, 305, 236, 305 + BAR, linkColour(s), PILL, PILL, PILL, PILL);
  textCentred(px, 309, sourceCode(s), BLACK, 1, 2);

  if (s.timeValid) {
    snprintf(buf, sizeof buf, "%s %02d %s", DAYS[t.tm_wday % 7], t.tm_mday, MONTHS[t.tm_mon % 12]);
    textCentred(px, 122, buf, LILAC, 2, 3);
    if (s.status[0] && s.statusColour != TAN) textCentred(px, 270, s.status, s.statusColour, 1, 2);
    else {
      formatStardateLine(buf, sizeof buf, t);
      textCentred(px, 270, buf, ICE, 1, 2);
    }
    float sec = t.tm_sec + s.milliseconds / 1000.0f;
    float minute = t.tm_min + sec / 60;
    float hour = (t.tm_hour % 12) + minute / 60;
    hand(px, hour * 30, 92, 16, 14, ORANGE);
    hand(px, minute * 6, 142, 16, 10, LILAC);
    hand(px, sec * 6, 150, 28, 4, RED);
    disc(px, CENTER, CENTER, 13, BLACK);
    disc(px, CENTER, CENTER, 10, ORANGE);
    disc(px, CENTER, CENTER, 4, BLACK);
  } else {
    textCentred(px, 186, "AWAITING", RED, 2, 3);
    textCentred(px, 214, "TIME SIGNAL", RED, 2, 3);
    textCentred(px, 270, s.status, s.statusColour, 1, 2);
  }
}

inline void drawStatic(uint16_t* px, const State& s) {
  if (s.analogue) drawAnalogueStatic(px, s); else drawDigitalStatic(px, s);
}
inline void drawLive(uint16_t* px, const State& s) {
  if (s.analogue) drawAnalogueLive(px, s); else drawDigitalLive(px, s);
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
    for (auto& b : base_) b = static_cast<uint16_t*>(alloc(sizeof(uint16_t) * SIZE * SIZE));
    if (!ring_ || !base_[0] || !base_[1]) return false;
    ringCount_ = 0;
    // Pack index (18 bits), segment (6 bits) and coverage (0..32, 6 bits).
    forEachRingPixel([&](int index, int seg, int q) {
      ring_[ringCount_++] = uint32_t(index) | uint32_t(seg) << 18 | uint32_t(q) << 24;
    });
    // Build every digit outline now, so no frame stalls on a new digit later.
    for (const char* c = "0123456789-"; *c; c++) {
      glyphCoverage(*c, 8, 8);     // HH:MM
      glyphCoverage(*c, 4, 4.5f);  // Seconds
    }
    return true;
  }

  void draw(uint16_t* px, const State& s) {
    int f = s.analogue ? 1 : 0;
    // The digital static layer holds HH:MM, so it changes once a minute.
    // The analogue one never depends on the time.
    uint32_t key = panelByteSwap ? 2u : 0u;
    if (!s.analogue) {
      key |= s.timeValid ? 1u : 0u;
      if (s.timeValid) key |= uint32_t(s.t.tm_hour * 60 + s.t.tm_min + 1) << 2;
    }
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
  uint16_t* base_[2] = {nullptr, nullptr};
  int ringCount_ = 0;
  bool valid_[2] = {false, false};
  uint32_t key_[2] = {0, 0}, rebuilds_ = 0;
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
