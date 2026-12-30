// Host tests for the calendar helpers and the watch face drawing code.
// Run test.ps1. Pass a folder to also write preview BMPs:  tests.exe <folder>
#include <algorithm>
#include <array>
#include <string>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>
#include "SkyPositions.h"
#include "WatchFace.h"
#include "CatalogCsv.h"

static int failures = 0;
#define CHECK(cond) do { if (!(cond)) { std::printf("FAIL line %d: %s\n", __LINE__, #cond); failures++; } } while (0)

// Seconds since 1970 for a UTC date (days-from-civil; no time zone involved).
static time_t utcSeconds(int y, int m, int d, int hh, int mm) {
  y -= m <= 2;
  long era = (y >= 0 ? y : y - 399) / 400;
  long yoe = y - era * 400;
  long doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
  long doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
  long days = era * 146097 + doe - 719468;
  return time_t(days) * 86400 + hh * 3600 + mm * 60;
}

static bool near(float a, float b, float tolerance) { return std::fabs(a - b) <= tolerance; }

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
  // Every screen, with and without time, at several hand positions.
  for (int pass = 0; pass < 4 * VIEW_COUNT; pass++) {
    s.view = View(pass / 4);
    s.timeValid = pass % 4 != 0;
    s.menuCurrent = pass % MENU_COUNT;
    s.swRunning = pass % 2 == 0;
    s.swElapsedMs = pass * 3723457u;  // Up to about 16 hours.
    s.swLapMs = pass * 61001u;
    s.swLastLapMs = 3600000u + pass;  // Over an hour: the long lap format.
    s.swLapCount = pass;
    s.t.tm_year = 126; s.t.tm_mon = 11; s.t.tm_mday = 15; s.t.tm_wday = 2;
    s.t.tm_yday = 348; s.t.tm_hour = 23 - pass; s.t.tm_min = pass * 13; s.t.tm_sec = 59 - pass * 7;
    s.milliseconds = 999;
    std::strcpy(s.status, "TEST");
    s.skyValid = pass % 2 == 1;
    s.skyAz = pass * 37.0f;
    s.skyAlt = pass * 11.0f - 90;
    s.skyFov = sky::zoom(sky::FOV_MAX, pass % 17);
    s.skyStars = pass % 3 != 0;
    s.skyStarsValid = pass % 4 != 1;
    SkyPositions::starMatrix(utcSeconds(2026, 1 + pass % 12, 10, pass, 0), 54.0, -1.2, 0.0, s.skyMatrix);
    s.tmSetMs = pass * 754321u;
    s.tmLeftMs = s.tmSetMs / (1 + pass % 3);
    s.tmRunning = pass % 4 == 1;
    s.tmPaused = pass % 4 == 2;
    s.tmFinished = pass % 4 == 3;
    s.tmField = pass % 3;
    for (int b = 0; b < SKY_BODIES; b++) {  // Spread out, some below the horizon.
      s.skyBodyAz[b] = b * 41.0f + pass;
      s.skyBodyAlt[b] = b * 13.0f - 30;
    }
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
  for (int frame = 0; frame < 80; frame++) {
    s.view = View((frame / 10) % VIEW_COUNT);
    s.menuCurrent = (frame / 3) % MENU_COUNT;  // Changes inside a run of menu frames.
    s.swRunning = frame % 4 != 0;
    s.swElapsedMs = frame * 1237u;
    s.swLapMs = frame * 311u;
    s.swLastLapMs = frame * 97u;
    s.swLapCount = frame / 9;
    s.timeValid = frame % 13 != 5;
    s.t.tm_hour = 9 + frame / 20;
    s.t.tm_min = 58 + frame / 7;        // Crosses a minute and an hour boundary.
    if (s.t.tm_min >= 60) { s.t.tm_min -= 60; s.t.tm_hour++; }
    s.t.tm_sec = (frame * 7) % 60;
    s.milliseconds = frame * 23 % 1000;
    s.animMs = frame * 137;
    s.link = frame % 3 == 0 ? chrono_util::Link::Syncing : chrono_util::Link::Synced;
    s.skyValid = frame % 7 != 3;
    s.skyFov = sky::zoom(sky::FOV_MAX, frame / 4 % 6);  // Zooms inside a run of sky frames.
    s.skyAz = frame < 45 ? 180 : 225;
    s.skyAlt = frame < 45 ? 90 : 20;
    s.skyStars = frame % 5 != 0;   // Toggles inside a run of sky frames.
    s.skyStarsValid = true;
    s.skyGeneration = frame / 6;   // Star positions update inside a run.
    SkyPositions::starMatrix(utcSeconds(2026, 12, 26, 21, s.skyGeneration), 54.0, -1.2, 0.0, s.skyMatrix);
    s.tmSetMs = 90000;
    s.tmLeftMs = 90000 - frame * 1000u;
    s.tmRunning = frame % 3 != 0;
    s.tmField = frame % 3;
    for (int b = 0; b < SKY_BODIES; b++) {
      s.skyBodyAz[b] = 150 + b * 12.0f + frame;
      s.skyBodyAlt[b] = 10 + b * 6.0f;
    }
    renderer.draw(fast.data(), s);
    drawFace(slow.data(), s);
    if (fast != slow) mismatches++;
  }
  CHECK(mismatches == 0);
  // The static layer is rebuilt only when needed, not every frame.
  CHECK(renderer.rebuilds() < 40);
}

// Cached glyph coverage must give exactly the same pixels as direct drawing.
static void testGlyphCache() {
  using namespace face;
  std::vector<uint16_t> a(SIZE * SIZE, lcars::LILAC), b(SIZE * SIZE, lcars::LILAC);
  const char chars[] = "0123456789-";
  for (int i = 0; chars[i]; i++) {
    strokeCharDirect(a.data(), chars[i], 20 + i * 30, 50, BIG_UNIT, BIG_STROKE, lcars::ORANGE);
    strokeChar(b.data(), chars[i], 20 + i * 30, 50, BIG_UNIT, BIG_STROKE, lcars::ORANGE);
    strokeCharDirect(a.data(), chars[i], 20 + i * 30, 200, SMALL_UNIT, SMALL_STROKE, lcars::PEACH);
    strokeChar(b.data(), chars[i], 20 + i * 30, 200, SMALL_UNIT, SMALL_STROKE, lcars::PEACH);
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
  s.swElapsedMs = 83456; s.swLapMs = 23456; s.swLastLapMs = 30000; s.swLapCount = 2; s.swRunning = true;
  for (int f = 0; f < VIEW_COUNT; f++) {
    s.view = View(f);
    drawFace(native.data(), s);
    panelByteSwap = true;
    renderer.draw(swapped.data(), s);
    panelByteSwap = false;
    for (int i = 0; i < SIZE * SIZE; i++)
      if (swapped[i] != uint16_t((native[i] >> 8) | (native[i] << 8))) { same = false; break; }
  }
  CHECK(same);
}

// pill() fills its middle directly; it must match the general rounded box.
static void testPill() {
  using namespace face;
  std::vector<uint16_t> fast(SIZE * SIZE), full(SIZE * SIZE);
  const int boxes[][4] = {{118, 38, 242, 59}, {112, 299, 176, 320}, {184, 299, 248, 320}, {-5, 10, 40, 31}, {300, 340, 365, 362}};
  bool same = true;
  for (auto& b : boxes) {
    std::fill(fast.begin(), fast.end(), 0);
    std::fill(full.begin(), full.end(), 0);
    float r = (b[3] - b[1]) / 2.0f;
    pill(fast.data(), b[0], b[1], b[2], b[3], lcars::VIOLET);
    box(full.data(), b[0], b[1], b[2], b[3], lcars::VIOLET, r, r, r, r);
    same = same && fast == full;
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

// ---- Starlink and facts ---------------------------------------------------------

// A Starlink-like orbit (made up, not a real satellite): 550 km, 53 degrees.
static OrbitElements testOrbit(double epoch, double raan, double anomaly, double inclination = 53.05,
                               uint32_t id = 90001) {
  OrbitElements e{};
  e.epoch = epoch;
  e.meanMotion = 15.06; e.eccentricity = 0.00015; e.inclination = inclination;
  e.raan = raan; e.argument = 90; e.anomaly = anomaly;
  e.bstar = 0.0002; e.ndot = 1e-5; e.nddot = 0;
  e.id = id;
  std::snprintf(e.name, sizeof e.name, "STARLINK-%u", unsigned(id));
  return e;
}

// SGP4 position and velocity at utc for elements e.
static bool sgp4At(const OrbitElements& e, double utc, double r[3], double v[3]) {
  std::vector<unsigned char> state(orbitStateSize());
  return orbitInit(&e, state.data()) && orbitPropagate(state.data(), utc, r, v);
}

// Test satellites over a store: Starlink-like shells round the Earth.
struct TestConstellation {
  std::vector<sat::Record> records;
  std::vector<std::array<char, sat::NAME_LEN>> names;
  sat::Store store;
  void build(double utc) {
    struct Shell { double inc; int planes, perPlane; };
    const Shell shells[] = {{53.05, 72, 22}, {43.0, 36, 22}, {70.0, 36, 20}, {97.6, 20, 20}};
    uint32_t id = 44000;
    for (const Shell& sh : shells)
      for (int p = 0; p < sh.planes; p++)
        for (int k = 0; k < sh.perPlane; k++) {
          OrbitElements e = testOrbit(utc - 3600, p * 360.0 / sh.planes, std::fmod(k * 360.0 / sh.perPlane + p * 3.1, 360.0),
                                      sh.inc, id++);
          double r[3], r1[3], v[3];
          double v1[3];
          if (!sgp4At(e, utc, r, v) || !sgp4At(e, utc + sat::RATE_SPAN_S, r1, v1)) continue;
          sat::Record rec = sat::makeRecord(r, v, r1, sat::RATE_SPAN_S, uint32_t(utc), e.id);
          records.push_back(rec);
          std::array<char, sat::NAME_LEN> n{};
          std::snprintf(n.data(), n.size(), "%s", e.name);
          names.push_back(n);
        }
    store.records = records.data();
    store.names = reinterpret_cast<char(*)[sat::NAME_LEN]>(names.data());
    store.count = int(records.size());
  }
};

static void testSatellites() {
  using namespace sat;
  const double t0 = double(utcSeconds(2026, 12, 26, 21, 0));
  // Moving a record along its orbit stays close to SGP4 for 15 minutes.
  OrbitElements e = testOrbit(t0 - 2 * 86400, 40, 10);
  double r[3], r1[3], v[3];
  double v1[3];
  CHECK(sgp4At(e, t0, r, v) && sgp4At(e, t0 + RATE_SPAN_S, r1, v1));
  Record rec = makeRecord(r, v, r1, RATE_SPAN_S, uint32_t(t0), e.id);
  const double ahead[] = {0, 60, 300, 450, 600};
  const double limitKm[] = {0.01, 0.1, 0.6, 1.5, 3};
  for (int i = 0; i < 5; i++) {
    double r2[3], v2[3];
    float p[3];
    CHECK(sgp4At(e, t0 + ahead[i], r2, v2));
    CHECK(positionAt(rec, t0 + ahead[i], p));
    double d = std::sqrt((p[0] - r2[0]) * (p[0] - r2[0]) + (p[1] - r2[1]) * (p[1] - r2[1]) + (p[2] - r2[2]) * (p[2] - r2[2]));
    if (d > limitKm[i]) std::printf("  extrapolated %g s: %.3f km from SGP4\n", ahead[i], d);
    CHECK(d <= limitKm[i]);
  }
  float p[3];
  CHECK(!positionAt(rec, t0 + MAX_EXTRAPOLATE_S + 1, p));  // Too old: hidden.

  // Compact (float) elements stay within a kilometre of the full ones.
  OrbitElements back = expand(compact(e));
  double rc[3], vc[3];
  CHECK(sgp4At(back, t0, rc, vc));
  double dc = std::sqrt((rc[0] - r[0]) * (rc[0] - r[0]) + (rc[1] - r[1]) * (rc[1] - r[1]) + (rc[2] - r[2]) * (rc[2] - r[2]));
  CHECK(dc < 1.0);

  // Sidereal angle: 280.46 degrees at J2000 noon.
  CHECK(near(float(sidereal(946728000) * 180 / 3.14159265358979), 280.460618f, 1e-4f));
  // A satellite 550 km straight above an observer at 0 N 0 E.
  double g = sidereal(t0);
  double above[3] = {(6378.137 + 550) * std::cos(g), (6378.137 + 550) * std::sin(g), 0};
  double along[3] = {-std::sin(g) * 7.6, std::cos(g) * 7.6, 0};
  auto recordFrom = [&](const double* pos, const double* vel, uint32_t id) {
    double later[3] = {pos[0] + vel[0], pos[1] + vel[1], pos[2] + vel[2]};  // One second on.
    return makeRecord(pos, vel, later, 1, uint32_t(t0), id);
  };
  Record overhead = recordFrom(above, along, 1);
  Frame f(t0, 0, 0, 0, nullptr);
  Look l;
  CHECK(look(overhead, f, true, l) && near(l.u, 1, 1e-4f) && near(l.range, 550, 0.1f));
  // Seen from the other side of the Earth it is below the horizon.
  Frame far(t0, 0, 180, 0, nullptr);
  CHECK(!look(overhead, far, true, l));
  CHECK(look(overhead, far, false, l) && l.u < -0.9f);
  // Shadow: the Sun along +x; behind the Earth is dark, beside it is lit.
  float sun[3] = {1, 0, 0};
  double behind[3] = {-6928, 0, 0}, side[3] = {-6928, 6500, 0}, vel[3] = {0, 0, 7.6};
  Frame lit(t0, 0, 0, 0, sun);
  CHECK(look(recordFrom(behind, vel, 2), lit, false, l) && !l.lit);
  CHECK(look(recordFrom(side, vel, 3), lit, false, l) && l.lit);

  // Records: a write in progress (odd seq) or no position is skipped.
  Record shared{};
  Record copy;
  CHECK(!readRecord(shared, copy));  // epoch 0.
  writeRecord(shared, rec);
  CHECK(readRecord(shared, copy) && copy.id == rec.id && copy.r[2] == rec.r[2] && shared.seq == 2);
  shared.seq = 3;
  CHECK(!readRecord(shared, copy));

  // CelesTrak's CSV columns, as served for GROUP=starlink.
  char header[] = "OBJECT_NAME,OBJECT_ID,EPOCH,MEAN_MOTION,ECCENTRICITY,INCLINATION,RA_OF_ASC_NODE,ARG_OF_PERICENTER,"
                  "MEAN_ANOMALY,EPHEMERIS_TYPE,CLASSIFICATION_TYPE,NORAD_CAT_ID,ELEMENT_SET_NO,REV_AT_EPOCH,BSTAR,"
                  "MEAN_MOTION_DOT,MEAN_MOTION_DDOT";
  char row[] = "STARLINK-1008,2019-074B,2026-12-26T08:12:34.123456,15.06391234,.0001234,53.0541,123.4567,89.1234,"
               "270.9876,0,U,44714,999,12345,.00012345,.00001234,0";
  CatalogCsv csv;
  CHECK(csv.header(header));
  OrbitElements parsed;
  CHECK(csv.row(row, parsed) && parsed.id == 44714 && std::strcmp(parsed.name, "STARLINK-1008") == 0);
  CHECK(near(float(parsed.inclination), 53.0541f, 1e-4f) && near(float(parsed.meanMotion), 15.0639123f, 1e-6f));

  // Store lookup by catalogue number.
  TestConstellation c;
  c.build(t0);
  CHECK(c.store.count > 3000);
  CHECK(findId(c.store, c.records[100].id, 100) == 100);
  CHECK(findId(c.store, c.records[100].id, 5) == 100);
  CHECK(findId(c.store, 1, 5) == -1);

  // On screen: some are up, a tap on one picks it, and tracking finds it.
  face::State s;
  s.view = face::View::Sats;
  s.skyValid = true;
  s.satStore = &c.store;
  s.satUtc = t0;
  int up = face::forEachSatellite(s, face::skyView(s), [](int, const Record&, const Look&, float, float, bool) {});
  CHECK(up > 50 && up < c.store.count / 3);
  float tx = 0, ty = 0;
  uint32_t want = 0;
  face::forEachSatellite(s, face::skyView(s), [&](int, const Record& r, const Look& lk, float x, float y, bool in) {
    if (in && !want && lk.u > 0.5f) { want = r.id; tx = x; ty = y; }
  });
  CHECK(want != 0);
  int index = -1;
  CHECK(face::satAt(s, int(tx), int(ty), &index) == want);
  s.satSelected = want;
  CHECK(face::satSelectedLook(s, l) && l.u > 0.45f);
}

static void testFacts() {
  using namespace face;
  CHECK(facts::COUNT >= 50);
  std::vector<uint16_t> px(SIZE * SIZE);
  for (int i = 0; i < facts::COUNT; i++) {
    const char* t = facts::TEXT[i];
    // Every character is one the font can draw (only spaces are blank).
    for (const char* c = t; *c; c++) {
      char u = *c >= 'a' && *c <= 'z' ? char(*c - 32) : *c;
      const uint8_t* g = glyph(u);
      bool blank = !(g[0] | g[1] | g[2] | g[3] | g[4]);
      if (blank != (u == ' ')) { std::printf("  fact %d: cannot draw '%c'\n", i + 1, *c); failures++; }
    }
    FactLayout L;
    bool fits = layoutFactBest(t, L);
    if (!fits) std::printf("  fact %d does not fit\n", i + 1);
    CHECK(fits);
    // Every word is shown, in order, nothing lost at line ends.
    std::string joined;
    for (int k = 0; k < L.lines; k++) {
      if (k) joined += ' ';
      joined.append(t + L.start[k], L.len[k]);
    }
    CHECK(joined == t);
    // Lines sit inside the circle and above the buttons.
    for (int k = 0; k < L.lines; k++) {
      int y = L.y0 + k * L.lineH, w = L.len[k] * 6 * L.sx - L.sx;
      float dy = std::max(std::fabs(y - CENTER), std::fabs(y + 7 * L.sy - CENTER));
      CHECK(w / 2.0f <= std::sqrt(FACT_RADIUS * FACT_RADIUS - dy * dy));
      CHECK(y >= FACT_TOP && y + 7 * L.sy <= FACT_BOTTOM);
    }
  }
  CHECK(factButtonAt(136, 290) == FACT_NEXT && factButtonAt(224, 290) == FACT_MENU && factButtonAt(180, 180) == -1);
}

static void writeBmp(const char* path, const uint16_t* px) {
  const int size = face::SIZE, row = size * 3;  // 360 * 3 is a multiple of 4.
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
      uint16_t c = dx * dx + dy * dy > face::CENTER * face::CENTER ? 0x2104 : px[y * size + x];  // Grey outside the glass.
      line[x * 3 + 0] = (c & 31) * 255 / 31;
      line[x * 3 + 1] = ((c >> 5) & 63) * 255 / 63;
      line[x * 3 + 2] = (c >> 11) * 255 / 31;
    }
    std::fwrite(line.data(), 1, row, f);
  }
  std::fclose(f);
}

// Azimuth and altitude of a deep-sky object by name, with the star matrix m.
static bool deepAltAz(const char* name, const float* m, float& az, float& alt) {
  for (const sky_stars::Deep& d : sky_stars::DEEP) {
    if (std::strcmp(d.name, name) != 0) continue;
    sky::V3 e = face::starENU(m, d.x, d.y, d.z);
    alt = std::asin(e.z) / sky::DEG;
    az = sky::wrapAzimuth(std::atan2(e.x, e.y) / sky::DEG);
    return true;
  }
  return false;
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

  s.view = View::Analogue;
  s.t.tm_hour = 10; s.t.tm_min = 9; s.t.tm_sec = 36; s.milliseconds = 400;
  drawFace(px.data(), s);
  std::snprintf(path, sizeof path, "%s/preview-analogue.bmp", folder);
  writeBmp(path, px.data());

  s.view = View::Menu;
  s.menuCurrent = MENU_CLOCK;
  drawFace(px.data(), s);
  std::snprintf(path, sizeof path, "%s/preview-menu.bmp", folder);
  writeBmp(path, px.data());

  s.view = View::Stopwatch;
  s.swRunning = true;
  s.swElapsedMs = 83456;  // 01:23.45
  s.swLapCount = 2;
  s.swLastLapMs = 30120;
  s.swLapMs = 23336;
  drawFace(px.data(), s);
  std::snprintf(path, sizeof path, "%s/preview-stopwatch.bmp", folder);
  writeBmp(path, px.data());

  s.swRunning = false;
  s.swElapsedMs = s.swLapMs = s.swLastLapMs = 0;
  s.swLapCount = 0;
  drawFace(px.data(), s);
  std::snprintf(path, sizeof path, "%s/preview-stopwatch-ready.bmp", folder);
  writeBmp(path, px.data());

  // Timer: setting minutes, and counting down.
  s.view = View::Timer;
  s.tmSetMs = s.tmLeftMs = (1 * 3600 + 30 * 60) * 1000u;
  s.tmField = countdown::MINUTES;
  drawFace(px.data(), s);
  std::snprintf(path, sizeof path, "%s/preview-timer-set.bmp", folder);
  writeBmp(path, px.data());
  s.tmRunning = true;
  s.tmLeftMs = (1 * 3600 + 12 * 60 + 9) * 1000u + 400;
  drawFace(px.data(), s);
  std::snprintf(path, sizeof path, "%s/preview-timer-running.bmp", folder);
  writeBmp(path, px.data());
  s.tmRunning = false; s.tmFinished = true; s.tmLeftMs = 0; s.animMs = 300;
  drawFace(px.data(), s);
  std::snprintf(path, sizeof path, "%s/preview-timer-up.bmp", folder);
  writeBmp(path, px.data());

  // Sky: real positions for 26 Dec 2026, 21:00 UTC, at the default location.
  SkyPositions positions;
  positions.update(utcSeconds(2026, 12, 26, 21, 0), 54.0, -1.2, 0.0);
  s.view = View::Sky;
  s.skyValid = true;
  s.skyStarsValid = SkyPositions::starMatrix(utcSeconds(2026, 12, 26, 21, 0), 54.0, -1.2, 0.0, s.skyMatrix);
  for (int b = 0; b < SKY_BODIES; b++) {
    s.skyBodyAz[b] = float(positions.bodies[b].azimuth);
    s.skyBodyAlt[b] = float(positions.bodies[b].altitude);
  }
  drawFace(px.data(), s);
  std::snprintf(path, sizeof path, "%s/preview-sky.bmp", folder);
  writeBmp(path, px.data());
  // Looking south-east at 60 degrees: Orion and Taurus.
  s.skyAz = 150; s.skyAlt = 30; s.skyFov = 60;
  drawFace(px.data(), s);
  std::snprintf(path, sizeof path, "%s/preview-sky-zoom.bmp", folder);
  writeBmp(path, px.data());
  s.skyStars = false;
  drawFace(px.data(), s);
  std::snprintf(path, sizeof path, "%s/preview-sky-nostars.bmp", folder);
  writeBmp(path, px.data());
  s.skyStars = true;
  s.skyAz = s.skyBodyAz[1]; s.skyAlt = s.skyBodyAlt[1];
  s.skyFov = 2.5f;
  s.skyFov = sky::zoom(s.skyFov, 0);  // Clamps to the closest zoom.
  drawFace(px.data(), s);
  std::snprintf(path, sizeof path, "%s/preview-sky-moon.bmp", folder);
  writeBmp(path, px.data());
  // Zoomed on deep-sky objects: star names and object names show.
  CHECK(deepAltAz("ORION NEBULA", s.skyMatrix, s.skyAz, s.skyAlt));
  s.skyFov = sky::zoom(sky::FOV_MAX, 10);
  drawFace(px.data(), s);
  std::snprintf(path, sizeof path, "%s/preview-sky-orion.bmp", folder);
  writeBmp(path, px.data());
  CHECK(deepAltAz("ANDROMEDA GALAXY", s.skyMatrix, s.skyAz, s.skyAlt));
  s.skyFov = sky::zoom(sky::FOV_MAX, 13);
  drawFace(px.data(), s);
  std::snprintf(path, sizeof path, "%s/preview-sky-andromeda.bmp", folder);
  writeBmp(path, px.data());
  CHECK(deepAltAz("CYGNUS X-1", s.skyMatrix, s.skyAz, s.skyAlt));
  s.skyFov = sky::zoom(sky::FOV_MAX, 9);
  drawFace(px.data(), s);
  std::snprintf(path, sizeof path, "%s/preview-sky-cygnus.bmp", folder);
  writeBmp(path, px.data());
  s.skyAz = 180; s.skyAlt = 90; s.skyFov = sky::FOV_MAX;

  // Starlink: made-up shells at the same time, dusk-ish lighting from the
  // real Sun direction.
  static TestConstellation constellation;
  const double t0 = double(utcSeconds(2026, 12, 26, 17, 0));
  constellation.build(t0);
  positions.update(time_t(t0), 54.0, -1.2, 0.0);
  for (int b = 0; b < SKY_BODIES; b++) {
    s.skyBodyAz[b] = float(positions.bodies[b].azimuth);
    s.skyBodyAlt[b] = float(positions.bodies[b].altitude);
  }
  SkyPositions::starMatrix(time_t(t0), 54.0, -1.2, 0.0, s.skyMatrix);
  s.satSunValid = SkyPositions::sunTeme(time_t(t0), s.satSun);
  s.view = View::Sats;
  s.satStore = &constellation.store;
  s.satUtc = t0;
  s.skyStars = false;
  drawFace(px.data(), s);
  std::snprintf(path, sizeof path, "%s/preview-sats.bmp", folder);
  writeBmp(path, px.data());
  // Tracking one, zoomed in on it.
  uint32_t pick = 0;
  sat::Look pl{};
  forEachSatellite(s, skyView(s), [&](int, const sat::Record& r, const sat::Look& l, float, float, bool in) {
    if (in && l.u > 0.6f && !pick) { pick = r.id; pl = l; }
  });
  s.satSelected = pick;
  s.skyAz = sky::wrapAzimuth(std::atan2(pl.e, pl.n) / sky::DEG);
  s.skyAlt = std::asin(pl.u) / sky::DEG;
  s.skyFov = 30;
  s.skyStars = true;
  drawFace(px.data(), s);
  std::snprintf(path, sizeof path, "%s/preview-sats-track.bmp", folder);
  writeBmp(path, px.data());
  sat::Store empty;
  s.satStore = &empty;
  s.satSelected = 0;
  std::strcpy(s.satStatus, "DOWNLOADING ORBITS");
  s.skyAz = 180; s.skyAlt = 90; s.skyFov = sky::FOV_MAX; s.skyStars = false;
  drawFace(px.data(), s);
  std::snprintf(path, sizeof path, "%s/preview-sats-nodata.bmp", folder);
  writeBmp(path, px.data());

  // Facts: the shortest and the longest.
  int shortest = 0, longest = 0;
  for (int i = 0; i < facts::COUNT; i++) {
    if (std::strlen(facts::TEXT[i]) < std::strlen(facts::TEXT[shortest])) shortest = i;
    if (std::strlen(facts::TEXT[i]) > std::strlen(facts::TEXT[longest])) longest = i;
  }
  s.view = View::Facts;
  s.factIndex = shortest;
  drawFace(px.data(), s);
  std::snprintf(path, sizeof path, "%s/preview-facts-short.bmp", folder);
  writeBmp(path, px.data());
  s.factIndex = longest;
  drawFace(px.data(), s);
  std::snprintf(path, sizeof path, "%s/preview-facts-long.bmp", folder);
  writeBmp(path, px.data());
  s.factIndex = 36;  // LCARS.
  drawFace(px.data(), s);
  std::snprintf(path, sizeof path, "%s/preview-facts.bmp", folder);
  writeBmp(path, px.data());

  State w;
  w.link = chrono_util::Link::Syncing; w.animMs = 1200;
  std::strcpy(w.status, "WIFI TIME SYNC");
  w.statusColour = lcars::ORANGE;
  drawFace(px.data(), w);
  std::snprintf(path, sizeof path, "%s/preview-waiting.bmp", folder);
  writeBmp(path, px.data());
}

static void testSkyGeometry() {
  using namespace sky;
  // Whole sky, looking straight up with north at the top: the horizon is the
  // edge, and east is on the left (as when lying on your back, head north).
  View dome(180, 90, 180, 150);
  float x, y, az, alt;
  CHECK(dome.project(0, 0, x, y) && near(x, 0, 0.1f) && near(y, -150, 0.1f));
  CHECK(dome.project(90, 0, x, y) && near(x, -150, 0.1f) && near(y, 0, 0.1f));
  CHECK(dome.project(180, 0, x, y) && near(y, 150, 0.1f));
  CHECK(dome.project(123, 90, x, y) && near(x, 0, 0.01f) && near(y, 0, 0.01f));
  CHECK(dome.project(0, 45, x, y) && near(y, -75, 0.1f));  // Equidistant: half way up is half way out.
  CHECK(!dome.project(0, -10, x, y));
  // Facing south, 90-degree view: south-west (45 degrees right) is on the right edge.
  View south(180, 0, 90, 150);
  CHECK(south.project(225, 0, x, y) && near(x, 150, 0.1f) && near(y, 0, 0.1f));
  CHECK(south.project(180, 30, x, y) && near(x, 0, 0.1f) && near(y, -100, 0.1f));
  CHECK(!south.project(270, 0, x, y));
  // Round trips in a range of views, and upAt agrees with the altitude.
  int bad = 0;
  for (float vAz = 0; vAz < 360; vAz += 50)
    for (float vAlt = -60; vAlt <= 90; vAlt += 30)
      for (float fov : {5.0f, 40.0f, 180.0f}) {
        View v(vAz, vAlt, fov, 150);
        for (int px = -140; px <= 140; px += 35)
          for (int py = -140; py <= 140; py += 35) {
            if (px * px + py * py > 145 * 145) continue;
            if (!v.unproject(float(px), float(py), az, alt)) { bad++; continue; }
            if (!v.project(az, alt, x, y) || !near(x, float(px), 0.1f) || !near(y, float(py), 0.1f)) bad++;
            if (!near(v.upAt(float(px), float(py)), std::sin(alt * DEG), 1e-4f)) bad++;
          }
      }
  CHECK(bad == 0);
  CHECK(!dome.unproject(150, 150, az, alt));
  // Knob zoom: 1.25x a click, held between the limits.
  CHECK(near(zoom(180, 1), 144, 0.01f) && zoom(180, -1) == FOV_MAX && zoom(5.5f, 3) == FOV_MIN);
  CHECK(near(zoom(zoom(100, 4), -4), 100, 0.01f));
  CHECK(near(zoomFraction(FOV_MAX), 0, 1e-5f) && near(zoomFraction(FOV_MIN), 1, 1e-5f));
  CHECK(near(wrapAzimuth(-45), 315, 1e-4f) && near(wrapAzimuth(405), 45, 1e-4f));
  // Manual drag: the point under the finger follows it.
  float pAz = 180, pAlt = 20;
  View before(pAz, pAlt, 60, 150);
  float tAz, tAlt;
  CHECK(before.unproject(30, 10, tAz, tAlt));  // Point under the finger.
  pan(pAz, pAlt, 60, 25, -15, 150);            // Finger moves right 25, up 15.
  View after(pAz, pAlt, 60, 150);
  CHECK(after.project(tAz, tAlt, x, y) && near(x, 55, 1.5f) && near(y, -5, 1.5f));
  CHECK(pAz < 180 && pAlt < 20);
  pAlt = 89;
  pan(pAz, pAlt, 180, 0, 100, 150);
  CHECK(pAlt == 90);  // Held at the zenith.
}

static void testSkyPositions() {
  // Midsummer noon UTC at 54 N, 1.2 W: the Sun is due south, about 59 degrees up.
  SkyPositions p;
  CHECK(p.update(utcSeconds(2026, 6, 21, 12, 0), 54.0, -1.2, 0.0));
  CHECK(p.bodies[0].altitude > 58.5 && p.bodies[0].altitude < 60.0);
  CHECK(p.bodies[0].azimuth > 174 && p.bodies[0].azimuth < 182);
  // Midnight: the Sun is well below the horizon in the north.
  CHECK(p.update(utcSeconds(2026, 6, 21, 0, 10), 54.0, -1.2, 0.0));
  CHECK(p.bodies[0].altitude < -10 && (p.bodies[0].azimuth > 330 || p.bodies[0].azimuth < 30));
  CHECK(!p.update(0, 54.0, -1.2, 0.0));  // Clock not set yet.
}

static void testSkyHits() {
  using namespace face;
  State s;
  s.view = View::Sky;
  s.skyAz = 200; s.skyAlt = 40; s.skyFov = 60;
  // The centre of the screen is the view direction.
  float az, alt;
  CHECK(skyPointAt(s, 180, 180, az, alt) && near(az, 200, 0.3f) && near(alt, 40, 0.3f));
  CHECK(!skyPointAt(s, 5, 5, az, alt));
  // A tap on a body finds it; nothing is found until positions are known.
  s.skyBodyAz[4] = 210; s.skyBodyAlt[4] = 45;  // Mars.
  for (int b = 0; b < SKY_BODIES; b++) if (b != 4) { s.skyBodyAz[b] = 20; s.skyBodyAlt[b] = -40; }
  float x, y;
  CHECK(skyView(s).project(210, 45, x, y));
  CHECK(skyBodyAt(s, int(CENTER + x), int(CENTER + y)) == -1);
  s.skyValid = true;
  CHECK(skyBodyAt(s, int(CENTER + x), int(CENTER + y)) == 4);
  CHECK(skyBodyAt(s, int(CENTER + x) + 12, int(CENTER + y)) == 4);  // Near enough.
  CHECK(skyBodyAt(s, int(CENTER - x), int(CENTER - y)) == -1);
  // The cached sky layer is keyed on the view.
  State t = s;
  t.skyFov = sky::zoom(s.skyFov, 1);
  CHECK(skyKey(t) != skyKey(s));
  t = s; t.skyAz += 45;
  CHECK(skyKey(t) != skyKey(s));
  t = s; t.skyStars = !s.skyStars;
  CHECK(skyKey(t) != skyKey(s));
  s.skyStarsValid = true; s.skyStars = true;
  t = s; t.skyGeneration++;
  CHECK(skyKey(t) != skyKey(s));
  t = s; t.skyGeneration++; t.skyStars = false; s.skyStars = false;
  CHECK(skyKey(t) == skyKey(s));  // Star updates do not matter with stars off.
  // Buttons are under their pills; the FOV readout and the window are not.
  auto mid = [](const Button& b, int& x, int& y) { x = (b.x0 + b.x1) / 2; y = (b.y0 + b.y1) / 2; };
  int bx, by;
  mid(SKY_STARS_BUTTON, bx, by); CHECK(skyButtonAt(bx, by) == SKY_STARS);
  mid(SKY_MENU_BUTTON, bx, by);  CHECK(skyButtonAt(bx, by) == SKY_MENU);
  mid(SKY_TOP_PILL, bx, by);     CHECK(skyButtonAt(bx, by) == SKY_RESET);
  mid(SKY_BOTTOM_PILL, bx, by);  CHECK(skyButtonAt(bx, by) == -1);
  CHECK(skyButtonAt(SKY_STARS_BUTTON.x0 + 2, SKY_STARS_BUTTON.y0 + 2) == SKY_STARS);
  CHECK(skyButtonAt(SKY_MENU_BUTTON.x1 - 2, SKY_MENU_BUTTON.y1 - 2) == SKY_MENU);
  CHECK(skyButtonAt(180, 180) == -1);

  // A tap near a named object picks it, with its direction; stars off, none.
  State o;
  o.view = View::Sky;
  o.skyStars = o.skyStarsValid = true;
  SkyPositions::starMatrix(utcSeconds(2026, 12, 26, 21, 0), 54.0, -1.2, 0.0, o.skyMatrix);
  float oaz, oalt, taz, talt;
  CHECK(deepAltAz("ORION NEBULA", o.skyMatrix, oaz, oalt));
  o.skyAz = oaz + 5; o.skyAlt = oalt; o.skyFov = 30;
  CHECK(skyView(o).project(oaz, oalt, x, y));
  const char* hit = skyObjectAt(o, int(CENTER + x) + 3, int(CENTER + y), taz, talt);
  CHECK(hit && std::strcmp(hit, "ORION NEBULA") == 0 && near(taz, oaz, 0.05f) && near(talt, oalt, 0.05f));
  CHECK(!skyObjectAt(o, int(CENTER + x) + 40, int(CENTER + y) + 40, taz, talt));
  o.skyStars = false;
  CHECK(!skyObjectAt(o, int(CENTER + x), int(CENTER + y), taz, talt));
}

static void testStars() {
  // fastAtan2 is accurate to about 1e-5 radians everywhere.
  float worst = 0;
  for (int i = 0; i < 3600; i++) {
    float a = i * 0.1f * sky::DEG, r = 0.3f + (i % 7);
    float y = r * std::sin(a), x = r * std::cos(a);
    float err = std::fabs(sky::fastAtan2(y, x) - std::atan2(y, x));
    if (err > 3.14159f) err = std::fabs(err - 6.2831853f);
    worst = std::fmax(worst, err);
  }
  CHECK(worst < 2e-5f);
  CHECK(sky::fastAtan2(0, 0) == 0);

  // Star matrix: Polaris stands at the observer's latitude in the north.
  float m[9];
  CHECK(SkyPositions::starMatrix(utcSeconds(2026, 12, 26, 21, 0), 54.0, -1.2, 0.0, m));
  auto toAltAz = [&](double raDeg, double decDeg, float& az, float& alt) {
    double ra = raDeg * 0.017453292519943295, dec = decDeg * 0.017453292519943295;
    sky::V3 q = {float(std::cos(dec) * std::cos(ra)), float(std::cos(dec) * std::sin(ra)), float(std::sin(dec))};
    sky::V3 e = {m[0] * q.x + m[1] * q.y + m[2] * q.z, m[3] * q.x + m[4] * q.y + m[5] * q.z,
                 m[6] * q.x + m[7] * q.y + m[8] * q.z};
    alt = std::asin(e.z) / sky::DEG;
    az = sky::wrapAzimuth(std::atan2(e.x, e.y) / sky::DEG);
  };
  float az, alt;
  toAltAz(37.95, 89.264, az, alt);  // Polaris.
  CHECK(near(alt, 54, 1.0f) && (az < 2 || az > 358));
  // Rows are orthonormal (a rotation).
  for (int r = 0; r < 3; r++)
    CHECK(near(m[r * 3] * m[r * 3] + m[r * 3 + 1] * m[r * 3 + 1] + m[r * 3 + 2] * m[r * 3 + 2], 1, 1e-4f));
  // Against Astronomy Engine's own route for Betelgeuse (RA 88.79, Dec 7.41):
  // precess to the equator of date, then the horizon without refraction.
  astro_time_t time = Astronomy_MakeTime(2026, 12, 26, 21, 0, 0);
  astro_observer_t observer = Astronomy_MakeObserver(54.0, -1.2, 0.0);
  astro_rotation_t eqjEqd = Astronomy_Rotation_EQJ_EQD(&time);
  astro_spherical_t sph = {ASTRO_SUCCESS, 7.407, 88.793, 1.0};
  astro_vector_t vec = Astronomy_VectorFromSphere(sph, time);
  astro_vector_t dated = Astronomy_RotateVector(eqjEqd, vec);
  astro_equatorial_t eq = Astronomy_EquatorFromVector(dated);
  astro_horizon_t hor = Astronomy_Horizon(&time, observer, eq.ra, eq.dec, REFRACTION_NONE);
  toAltAz(88.793, 7.407, az, alt);
  CHECK(near(alt, float(hor.altitude), 0.02f) && near(az, float(hor.azimuth), 0.05f));
  CHECK(!SkyPositions::starMatrix(0, 54.0, -1.2, 0.0, m));

  // Catalogue sanity: brightest first, unit vectors, figures in range.
  using namespace sky_stars;
  CHECK(STAR_COUNT > 800 && STARS[0].mag20 < STARS[STAR_COUNT - 1].mag20);
  bool units = true, ranges = true;
  for (int i = 0; i < STAR_COUNT; i++) {
    float l = std::sqrt(float(STARS[i].x) * STARS[i].x + float(STARS[i].y) * STARS[i].y + float(STARS[i].z) * STARS[i].z);
    units = units && near(l / SCALE, 1, 1e-3f);
  }
  for (int i = 0; i < SEGMENT_COUNT; i++) ranges = ranges && SEGMENTS[i][0] < VERTEX_COUNT && SEGMENTS[i][1] < VERTEX_COUNT;
  for (int i = 0; i < FIGURE_COUNT; i++) ranges = ranges && FIGURES[i].first + FIGURES[i].count <= SEGMENT_COUNT;
  CHECK(units && ranges && FIGURE_COUNT == 46);

  // Star names: brightest first, every character in the panel font.
  auto drawable = [](const char* n) {
    for (; *n; n++)
      if (!((*n >= 'A' && *n <= 'Z') || (*n >= '0' && *n <= '9') || std::strchr(" -./*", *n))) return false;
    return true;
  };
  bool ordered = true, fonts = true;
  for (int i = 0; i < STAR_NAME_COUNT; i++) {
    ordered = ordered && STAR_NAMES[i].star < STAR_COUNT && (i == 0 || STAR_NAMES[i].star > STAR_NAMES[i - 1].star);
    fonts = fonts && drawable(STAR_NAMES[i].name);
  }
  CHECK(STAR_NAME_COUNT > 300 && ordered && std::strcmp(STAR_NAMES[0].name, "SIRIUS") == 0);
  // Deep-sky objects: kinds in range, brightest first, seven black holes.
  int holes = 0;
  bool kinds = true;
  for (int i = 0; i < DEEP_COUNT; i++) {
    kinds = kinds && DEEP[i].kind <= face::BLACK_HOLE && (i == 0 || DEEP[i].mag10 >= DEEP[i - 1].mag10);
    fonts = fonts && drawable(DEEP[i].name);
    holes += DEEP[i].kind == face::BLACK_HOLE;
  }
  CHECK(DEEP_COUNT > 130 && kinds && fonts && holes == 7);
  // Zooming in shows more: fainter objects and more names.
  CHECK(face::deepMagLimit(1) > face::deepMagLimit(0) && face::starNameLimit(0) < -0.9f && face::starNameLimit(1) > 4.5f);

  // Segment clipping to the window.
  float x0 = -200, y0 = 0, x1 = 200, y1 = 0;
  CHECK(face::clipToCircle(x0, y0, x1, y1, 150) && near(x0, -150, 0.01f) && near(x1, 150, 0.01f));
  x0 = -200; y0 = 160; x1 = 200; y1 = 160;
  CHECK(!face::clipToCircle(x0, y0, x1, y1, 150));
  x0 = 10; y0 = 10; x1 = 20; y1 = 30;
  CHECK(face::clipToCircle(x0, y0, x1, y1, 150) && x0 == 10 && y1 == 30);
}

static void testCountdown() {
  using namespace countdown;
  Countdown c;  // Starts at 5 minutes.
  CHECK(c.remaining(0) == 300000 && !c.paused() && c.canStart());
  c.adjust(MINUTES, -5);
  CHECK(c.setMs == 0 && !c.canStart());
  c.adjust(HOURS, -1);   // Wraps to 99 hours.
  c.adjust(MINUTES, 61); // 0 + 61 wraps to 1.
  c.adjust(SECONDS, -1); // Wraps to 59.
  CHECK(c.setMs == (99u * 3600 + 1 * 60 + 59) * 1000 && c.leftMs == c.setMs);
  c.adjust(HOURS, 1);    // 99 -> 0.
  CHECK(c.setMs == 119000);
  c.startPause(1000);
  CHECK(c.running && c.remaining(31000) == 89000);
  c.adjust(MINUTES, 5);  // Ignored while running.
  CHECK(c.setMs == 119000);
  c.startPause(31000);   // Pause.
  CHECK(!c.running && c.paused() && c.remaining(99999) == 89000);
  c.startPause(50000);   // Resume.
  CHECK(!c.update(138999) && c.remaining(138999) == 1);
  CHECK(c.update(139000) && c.finished && !c.running && c.remaining(140000) == 0);
  CHECK(!c.update(139500));  // Only once.
  c.startPause(140000);      // Cannot start while the alarm is on.
  CHECK(!c.running);
  c.reset();
  CHECK(!c.finished && c.leftMs == 119000 && !c.paused());
  // Ends correctly across millis() wrapping.
  Countdown w;
  w.startPause(0xFFFFFF00u);
  CHECK(w.remaining(0x100u) == 300000 - 0x200u);
  // The display rounds up: 00:00:01 until the very end.
  char buf[16];
  format(buf, sizeof buf, 1);
  CHECK(std::strcmp(buf, "00:00:01") == 0);
  format(buf, sizeof buf, (12u * 3600 + 34 * 60 + 56) * 1000);
  CHECK(std::strcmp(buf, "12:34:56") == 0);
  // Timer tap areas match the fields drawn.
  using namespace face;
  for (int f = 0; f < 3; f++) CHECK(timerFieldAt(TM_FIELD_CX[f], 150) == f && timerFieldAt(TM_FIELD_CX[f], 176) == f);
  CHECK(timerFieldAt(180, 290) == -1);
}

static void testStopwatch() {
  using namespace stopwatch;
  Stopwatch sw;
  CHECK(sw.elapsed(5000) == 0);
  sw.startStop(1000);                  // Start.
  CHECK(sw.running && sw.elapsed(3500) == 2500);
  sw.lapOrReset(4000);                 // Lap 1 = 3.000 s.
  CHECK(sw.lapCount == 1 && sw.lastLapMs == 3000 && sw.currentLap(4500) == 500);
  sw.startStop(5000);                  // Stop at 4.000 s.
  CHECK(!sw.running && sw.elapsed(99999) == 4000 && sw.currentLap(99999) == 1000);
  sw.startStop(10000);                 // Resume: the pause is not counted.
  CHECK(sw.elapsed(11000) == 5000);
  sw.lapOrReset(12000);                // Lap 2 = 6.000 - 3.000.
  CHECK(sw.lapCount == 2 && sw.lastLapMs == 3000);
  sw.startStop(12000);
  sw.lapOrReset(13000);                // Stopped: reset.
  CHECK(!sw.running && sw.elapsed(20000) == 0 && sw.lapCount == 0 && sw.lastLapMs == 0);
  sw.startStop(0);
  CHECK(sw.elapsed(200u * 3600 * 1000) == MAX_MS);  // Caps at 99:59:59.99.
  // The start time can be just before millis() wraps.
  Stopwatch wrap;
  wrap.startStop(0xFFFFFF00u);
  CHECK(wrap.elapsed(0x100u) == 0x200u);

  Parts p = split(3723456);  // 1 h 2 min 3.456 s
  CHECK(p.hours == 1 && p.minutes == 2 && p.seconds == 3 && p.centis == 45);
  char buf[32];
  formatLap(buf, sizeof buf, 3, 83456);
  CHECK(std::strcmp(buf, "LAP 03 01:23.45") == 0);
  formatLap(buf, sizeof buf, 12, 3723456);
  CHECK(std::strcmp(buf, "LAP 12 1:02:03") == 0);
}

// Taps must land on the item or button that is drawn there.
static void testHitAreas() {
  using namespace face;
  for (int i = 0; i < MENU_COUNT; i++) {
    float x, y;
    menuItemCentre(i, x, y);
    CHECK(menuItemAt(int(x), int(y)) == i);
    CHECK(menuItemAt(int(x), int(y + MENU_DISC - 2)) == i);
  }
  CHECK(menuItemAt(int(CENTER), int(CENTER)) == -1);
  CHECK(menuItemAt(int(CENTER), 20) == -1);
  for (int b = 0; b < 2; b++) {
    const Button& r = SW_BUTTONS[b];
    CHECK(stopwatchButtonAt((r.x0 + r.x1) / 2, (r.y0 + r.y1) / 2) == b);
    CHECK(stopwatchButtonAt(r.x0 + 2, r.y0 + 2) == b);
    CHECK(stopwatchButtonAt(r.x1 - 2, r.y1 - 2) == b);
  }
  CHECK(stopwatchButtonAt(180, 150) == -1);  // The digits are not a button.
}

int main(int argc, char** argv) {
  testCalendar();
  testStopwatch();
  testHitAreas();
  testSkyGeometry();
  testSatellites();
  testFacts();
  testSkyPositions();
  testSkyHits();
  testStars();
  testCountdown();
  testDrawing();
  testRendererMatchesReference();
  testGlyphCache();
  testPanelByteOrder();
  testSlide();
  testCapsuleSpans();
  testPill();
  if (argc > 1) writePreviews(argv[1]);
  if (failures) { std::printf("%d test(s) failed\n", failures); return 1; }
  std::printf("All LCARS watch tests passed\n");
  return 0;
}
