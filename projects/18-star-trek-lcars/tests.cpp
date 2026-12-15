// Host tests for the calendar helpers and the watch face drawing code.
// Run test.ps1. Pass a folder to also write preview BMPs:  tests.exe <folder>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>
#include "WatchFace.h"

static int failures = 0;
#define CHECK(cond) do { if (!(cond)) { std::printf("FAIL line %d: %s\n", __LINE__, #cond); failures++; } } while (0)

static void testCalendar() {
  using namespace chrono_util;
  CHECK(isLeap(2024) && !isLeap(2026) && !isLeap(1900) && isLeap(2000));
  // ISO weeks: 15 Dec 2026 is a Tuesday in week 51.
  CHECK(isoWeek(2026, 348, 2) == 51);
  // 1 Jan 2027 is a Friday: still week 53 of 2026 (2026 starts on a Thursday).
  CHECK(weeksInIsoYear(2026) == 53);
  CHECK(isoWeek(2027, 0, 5) == 53);
  // 29 Dec 2025 (Monday) belongs to week 1 of 2026.
  CHECK(isoWeek(2025, 362, 1) == 1);
  // 1 Jan 2024 was a Monday, week 1.
  CHECK(isoWeek(2024, 0, 1) == 1);

  char sd[16];
  formatStardate(sd, sizeof sd, stardate(2026, 348, 12, 0, 0));  // 15 Dec 2026 noon
  CHECK(std::strcmp(sd, "26954.7") == 0);
  formatStardate(sd, sizeof sd, stardate(2027, 0, 0, 0, 0));
  CHECK(std::strcmp(sd, "27000.0") == 0);
  formatStardate(sd, sizeof sd, stardate(2026, 364, 23, 59, 59));  // never rounds up to 27000
  CHECK(std::strcmp(sd, "26999.9") == 0);

  CHECK(linkState(false, true, true, 0, 100) == Link::Off);
  CHECK(linkState(true, true, false, 0, 100) == Link::Syncing);
  CHECK(linkState(true, false, false, 0, 100) == Link::Stale);
  CHECK(linkState(true, false, true, 50, 100) == Link::Synced);
  CHECK(linkState(true, false, true, 101, 100) == Link::Stale);

  CHECK(reached(10, 10) && !reached(9, 10));
  CHECK(reached(5, 0xFFFFFFF0u));  // Deadline just before millis() wrapped.
}

static void testDrawing() {
  using namespace face;
  CHECK(blend(lcars::BLACK, lcars::ORANGE, 1) == lcars::ORANGE);
  CHECK(blend(lcars::ORANGE, lcars::BLACK, 1) == lcars::BLACK);
  CHECK(blend(lcars::ORANGE, lcars::ICE, 0) == lcars::ORANGE);

  // Guard pixels either side of the frame catch writes outside the buffer.
  std::vector<uint16_t> buffer(SIZE * SIZE + 2, 0xBEEF);
  uint16_t* px = buffer.data() + 1;
  State s;
  // Both faces, with and without time, at several hand positions.
  for (int pass = 0; pass < 8; pass++) {
    s.analogue = pass >= 4;
    s.timeValid = pass % 4 != 0;
    s.t.tm_year = 126; s.t.tm_mon = 11; s.t.tm_mday = 15; s.t.tm_wday = 2;
    s.t.tm_yday = 348; s.t.tm_hour = 23 - pass; s.t.tm_min = pass * 13; s.t.tm_sec = 59 - pass * 7;
    s.milliseconds = 999;
    std::strcpy(s.status, "TEST");
    drawFace(px, s);
    CHECK(buffer.front() == 0xBEEF && buffer.back() == 0xBEEF);
    // Nothing but the ring may be drawn outside the safe circle.
    bool outside = false;
    for (int y = 0; y < SIZE; y++)
      for (int x = 0; x < SIZE; x++) {
        float dx = x + 0.5f - CENTER, dy = y + 0.5f - CENTER, r = std::sqrt(dx * dx + dy * dy);
        if (px[y * SIZE + x] != lcars::BLACK && r > lcars::SAFE_RADIUS + 1 && r < lcars::RING_IN - 1) outside = true;
      }
    CHECK(!outside);
  }
}

// The watch uses the cached Renderer; it must match drawFace pixel for pixel,
// including when the minute, face or time validity changes between frames.
static void testRendererMatchesReference() {
  using namespace face;
  std::vector<uint16_t> fast(SIZE * SIZE), slow(SIZE * SIZE);
  Renderer renderer;
  CHECK(renderer.begin([](size_t n) { return std::malloc(n); }));
  State s;
  s.t.tm_year = 126; s.t.tm_mon = 11; s.t.tm_mday = 15; s.t.tm_wday = 2; s.t.tm_yday = 348;
  s.link = chrono_util::Link::Synced; s.source = Source::Ntp;
  std::strcpy(s.status, "NTP SYNC 14:02");
  int mismatches = 0;
  for (int frame = 0; frame < 40; frame++) {
    s.analogue = (frame / 10) % 2 == 1;
    s.timeValid = frame % 13 != 5;
    s.t.tm_hour = 9 + frame / 20;
    s.t.tm_min = 58 + frame / 7;        // Crosses a minute and an hour boundary.
    if (s.t.tm_min >= 60) { s.t.tm_min -= 60; s.t.tm_hour++; }
    s.t.tm_sec = (frame * 7) % 60;
    s.milliseconds = frame * 23 % 1000;
    s.animMs = frame * 137;
    s.link = frame % 3 == 0 ? chrono_util::Link::Syncing : chrono_util::Link::Synced;
    renderer.draw(fast.data(), s);
    drawFace(slow.data(), s);
    if (fast != slow) mismatches++;
  }
  CHECK(mismatches == 0);
  // The static layer is rebuilt only when needed, not every frame.
  CHECK(renderer.rebuilds() < 25);
}

// Cached glyph coverage must give exactly the same pixels as direct drawing.
static void testGlyphCache() {
  using namespace face;
  std::vector<uint16_t> a(SIZE * SIZE, lcars::LILAC), b(SIZE * SIZE, lcars::LILAC);
  const char chars[] = "0123456789-";
  for (int i = 0; chars[i]; i++) {
    strokeCharDirect(a.data(), chars[i], 40 + i * 30, 50, 8, 8, lcars::ORANGE);
    strokeChar(b.data(), chars[i], 40 + i * 30, 50, 8, 8, lcars::ORANGE);
    strokeCharDirect(a.data(), chars[i], 40 + i * 30, 200, 4, 4.5f, lcars::PEACH);
    strokeChar(b.data(), chars[i], 40 + i * 30, 200, 4, 4.5f, lcars::PEACH);
  }
  CHECK(a == b);
}

// With panelByteSwap set, output must be the byte-swapped reference image.
static void testPanelByteOrder() {
  using namespace face;
  std::vector<uint16_t> native(SIZE * SIZE), swapped(SIZE * SIZE);
  Renderer renderer;
  CHECK(renderer.begin([](size_t n) { return std::malloc(n); }));
  State s;
  s.timeValid = true;
  s.t.tm_year = 126; s.t.tm_mon = 11; s.t.tm_mday = 15; s.t.tm_wday = 2; s.t.tm_yday = 348;
  s.t.tm_hour = 14; s.t.tm_min = 27; s.t.tm_sec = 36;
  bool same = true;
  for (int f = 0; f < 2; f++) {
    s.analogue = f == 1;
    drawFace(native.data(), s);
    panelByteSwap = true;
    renderer.draw(swapped.data(), s);
    panelByteSwap = false;
    for (int i = 0; i < SIZE * SIZE; i++)
      if (swapped[i] != uint16_t((native[i] >> 8) | (native[i] << 8))) { same = false; break; }
  }
  CHECK(same);
}

// capsule() only visits pixels near the line in each row; a full bounding-box
// scan with the same per-pixel maths must give the same image at any angle.
static void testCapsuleSpans() {
  using namespace face;
  std::vector<uint16_t> fast(SIZE * SIZE), full(SIZE * SIZE);
  bool same = true;
  for (int deg = 0; deg < 360 && same; deg += 7) {
    for (float width : {4.0f, 10.0f, 20.0f}) {
      std::fill(fast.begin(), fast.end(), lcars::BLACK);
      std::fill(full.begin(), full.end(), lcars::BLACK);
      float a = deg * 0.01745329f, x0 = CENTER - 20 * std::sin(a), y0 = CENTER + 20 * std::cos(a);
      float x1 = CENTER + 150 * std::sin(a), y1 = CENTER - 150 * std::cos(a);
      capsule(fast.data(), x0, y0, x1, y1, width, lcars::ORANGE);
      float hw = width / 2, ex = x1 - x0, ey = y1 - y0, len2 = ex * ex + ey * ey, len = std::sqrt(len2);
      float nx = ex / len, ny = ey / len, inv = 1 / len2;
      fillSdf(full.data(), 0, 0, SIZE - 1, SIZE - 1, lcars::ORANGE, [&](float x, float y) {
        float across = std::fabs((x - x0) * ny - (y - y0) * nx) - hw;
        if (across >= 0.5f) return across;
        float t = ((x - x0) * ex + (y - y0) * ey) * inv;
        t = t < 0 ? 0 : (t > 1 ? 1 : t);
        return length(x - (x0 + t * ex), y - (y0 + t * ey)) - hw;
      });
      if (fast != full) { same = false; std::printf("capsule mismatch at %d deg, width %g\n", deg, width); }
    }
  }
  CHECK(same);
}

static void testSlide() {
  using namespace face;
  std::vector<uint16_t> from(SIZE * SIZE), to(SIZE * SIZE), out(SIZE * SIZE);
  for (int i = 0; i < SIZE * SIZE; i++) { from[i] = uint16_t(i); to[i] = uint16_t(i ^ 0xA5A5); }
  for (int d = 0; d < 4; d++) {
    Slide dir = Slide(d);
    composeSlide(out.data(), from.data(), to.data(), dir, 0);
    CHECK(out == from);
    composeSlide(out.data(), from.data(), to.data(), dir, SIZE);
    CHECK(out == to);
  }
  const int off = 100, y = 7, x = 50;
  composeSlide(out.data(), from.data(), to.data(), Slide::Left, off);
  CHECK(out[y * SIZE + x] == from[y * SIZE + x + off]);                // Old face shifted left.
  CHECK(out[y * SIZE + SIZE - off + x] == to[y * SIZE + x]);           // New face's left edge.
  composeSlide(out.data(), from.data(), to.data(), Slide::Right, off);
  CHECK(out[y * SIZE + off + x] == from[y * SIZE + x]);
  CHECK(out[y * SIZE + x] == to[y * SIZE + SIZE - off + x]);
  composeSlide(out.data(), from.data(), to.data(), Slide::Up, off);
  CHECK(out[y * SIZE + x] == from[(y + off) * SIZE + x]);
  CHECK(out[(SIZE - off + y) * SIZE + x] == to[y * SIZE + x]);
  composeSlide(out.data(), from.data(), to.data(), Slide::Down, off);
  CHECK(out[(off + y) * SIZE + x] == from[y * SIZE + x]);
  CHECK(out[y * SIZE + x] == to[(SIZE - off + y) * SIZE + x]);
  CHECK(slideEase(0) == 0 && slideEase(1) == 1 && slideEase(0.5f) > 0.5f);
}

static void writeBmp(const char* path, const uint16_t* px) {
  const int size = face::SIZE, row = size * 3;  // 412 * 3 is a multiple of 4.
  unsigned char header[54] = {'B', 'M'};
  auto put32 = [&](int at, unsigned v) { for (int i = 0; i < 4; i++) header[at + i] = (v >> (8 * i)) & 255; };
  put32(2, 54 + row * size); put32(10, 54); put32(14, 40); put32(18, size); put32(22, size);
  header[26] = 1; header[28] = 24;
  FILE* f = std::fopen(path, "wb");
  if (!f) { std::printf("Cannot write %s\n", path); failures++; return; }
  std::fwrite(header, 1, 54, f);
  std::vector<unsigned char> line(row);
  for (int y = size - 1; y >= 0; y--) {
    for (int x = 0; x < size; x++) {
      float dx = x + 0.5f - face::CENTER, dy = y + 0.5f - face::CENTER;
      uint16_t c = dx * dx + dy * dy > 206.0f * 206.0f ? 0x2104 : px[y * size + x];  // Grey outside the glass.
      line[x * 3 + 0] = (c & 31) * 255 / 31;
      line[x * 3 + 1] = ((c >> 5) & 63) * 255 / 63;
      line[x * 3 + 2] = (c >> 11) * 255 / 31;
    }
    std::fwrite(line.data(), 1, row, f);
  }
  std::fclose(f);
}

static void writePreviews(const char* folder) {
  using namespace face;
  std::vector<uint16_t> px(SIZE * SIZE);
  char path[512];
  State s;
  s.timeValid = true;
  s.t.tm_year = 126; s.t.tm_mon = 11; s.t.tm_mday = 15; s.t.tm_wday = 2;
  s.t.tm_yday = 348; s.t.tm_hour = 14; s.t.tm_min = 27; s.t.tm_sec = 36;
  s.link = chrono_util::Link::Synced; s.source = Source::Ntp;
  std::strcpy(s.zone, "GMT");
  std::strcpy(s.status, "NTP SYNC 14:02");
  drawFace(px.data(), s);
  std::snprintf(path, sizeof path, "%s/preview-synced.bmp", folder);
  writeBmp(path, px.data());

  s.analogue = true;
  s.t.tm_hour = 10; s.t.tm_min = 9; s.t.tm_sec = 36; s.milliseconds = 400;
  drawFace(px.data(), s);
  std::snprintf(path, sizeof path, "%s/preview-analogue.bmp", folder);
  writeBmp(path, px.data());

  State w;
  w.link = chrono_util::Link::Syncing; w.animMs = 1200;
  std::strcpy(w.status, "WIFI TIME SYNC");
  w.statusColour = lcars::ORANGE;
  drawFace(px.data(), w);
  std::snprintf(path, sizeof path, "%s/preview-waiting.bmp", folder);
  writeBmp(path, px.data());
}

int main(int argc, char** argv) {
  testCalendar();
  testDrawing();
  testRendererMatchesReference();
  testGlyphCache();
  testPanelByteOrder();
  testSlide();
  testCapsuleSpans();
  if (argc > 1) writePreviews(argv[1]);
  if (failures) { std::printf("%d test(s) failed\n", failures); return 1; }
  std::printf("All LCARS watch tests passed\n");
  return 0;
}
