#pragma once
#include <math.h>
#include <stdint.h>
#include <string.h>
#include "Orbit.h"

// Starlink positions for the SATS screen, with no Arduino dependency so
// tests.cpp can check them against SGP4.
//
// SGP4 runs in double precision, which the ESP32-S3 does in software: about a
// millisecond per satellite, so a pass over ten thousand Starlinks takes many
// seconds. So a background task runs SGP4 for each satellite in turn and
// stores a Record: its position and the orbit's plane and rate at that
// moment. Each frame then moves every satellite along that orbit to the
// current time in float (circular-orbit rotation: Starlink orbits are almost
// round, so over a few minutes this stays within a few hundred metres of
// SGP4), turns it with the Earth, and looks at it from the observer.
namespace sat {

constexpr int MAX_SATS = 16000;               // CelesTrak listed about 10,000 in 2026.
constexpr int NAME_LEN = 20;                  // "STARLINK-12345" and room to spare.
constexpr float EARTH_RADIUS_KM = 6378.137f;
constexpr float MAX_EXTRAPOLATE_S = 600;      // Hide a record older than this (about 2 km off by then).
constexpr double MAX_ELEMENT_AGE_DAYS = 7;    // Hide orbits with older elements.

// Orbital elements in 48 bytes instead of 112. Float keeps 7 significant
// digits: the mean motion to 1e-6 revolutions a day, angles to 0.00003
// degrees, which moves a Starlink by well under a kilometre in a week.
struct Elements {
  double epoch;  // UTC Unix seconds.
  float meanMotion, eccentricity, inclination, raan, argument, anomaly, bstar, ndot, nddot;
  uint32_t id;
};
inline Elements compact(const OrbitElements& e) {
  return {e.epoch, float(e.meanMotion), float(e.eccentricity), float(e.inclination), float(e.raan),
          float(e.argument), float(e.anomaly), float(e.bstar), float(e.ndot), float(e.nddot), e.id};
}
inline OrbitElements expand(const Elements& c) {
  OrbitElements e{};
  e.epoch = c.epoch;
  e.meanMotion = c.meanMotion; e.eccentricity = c.eccentricity; e.inclination = c.inclination;
  e.raan = c.raan; e.argument = c.argument; e.anomaly = c.anomaly;
  e.bstar = c.bstar; e.ndot = c.ndot; e.nddot = c.nddot;
  e.id = c.id;
  return e;
}

// One satellite's position at a moment, in the TEME frame SGP4 uses (km):
// r is the position, q is r turned a quarter turn forward round the orbit
// (same length), w the angular rate in radians per second, k the rate the
// radius grows. At time epoch + t the satellite is at
// (r cos(wt) + q sin(wt)) (1 + kt).
//
// The background task writes records while the screen reads them, so each
// is guarded by seq (a seqlock): odd while being written. A reader that sees
// seq change, or odd, skips that satellite for one frame.
struct Record {
  volatile uint32_t seq;
  uint32_t epoch;  // UTC seconds; 0 = no position.
  uint32_t id;     // NORAD catalogue number.
  float r[3], q[3], w;
  float k;  // Radius change per second, as a fraction of the radius.
};

inline void writeRecord(Record& dst, const Record& v) {
  uint32_t s = dst.seq + 1;
  dst.seq = s;  // Odd: being written.
  __sync_synchronize();
  dst.epoch = v.epoch; dst.id = v.id; dst.w = v.w; dst.k = v.k;
  for (int i = 0; i < 3; i++) { dst.r[i] = v.r[i]; dst.q[i] = v.q[i]; }
  __sync_synchronize();
  dst.seq = s + 1;
}
inline bool readRecord(const Record& src, Record& out) {
  uint32_t a = src.seq;
  __sync_synchronize();
  out.epoch = src.epoch; out.id = src.id; out.w = src.w; out.k = src.k;
  for (int i = 0; i < 3; i++) { out.r[i] = src.r[i]; out.q[i] = src.q[i]; }
  __sync_synchronize();
  return a == src.seq && !(a & 1) && out.epoch != 0;
}

// Record from SGP4's position r0 and velocity v0 (km, km/s) at epoch and its
// position r1 dt seconds later. The angular rate comes from the angle between
// r0 and r1, the radial rate from v0: the Earth's flattening makes even a
// round orbit's radius rise and fall by several km, which a fixed radius would
// miss.
inline Record makeRecord(const double r0[3], const double v0[3], const double r1[3], double dt, uint32_t epoch,
                         uint32_t id) {
  Record out{};
  out.epoch = epoch;
  out.id = id;
  double n0 = sqrt(r0[0] * r0[0] + r0[1] * r0[1] + r0[2] * r0[2]);
  if (!(n0 > 0) || !(dt > 0)) { out.epoch = 0; return out; }
  double u[3] = {r0[0] / n0, r0[1] / n0, r0[2] / n0};
  double along = r1[0] * u[0] + r1[1] * u[1] + r1[2] * u[2];
  double perp[3] = {r1[0] - u[0] * along, r1[1] - u[1] * along, r1[2] - u[2] * along};
  double np = sqrt(perp[0] * perp[0] + perp[1] * perp[1] + perp[2] * perp[2]);
  if (!(np > 0)) { out.epoch = 0; return out; }
  for (int i = 0; i < 3; i++) { out.r[i] = float(r0[i]); out.q[i] = float(perp[i] / np * n0); }
  out.w = float(atan2(np, along) / dt);
  out.k = float((v0[0] * u[0] + v0[1] * u[1] + v0[2] * u[2]) / n0);
  return out;
}
constexpr double RATE_SPAN_S = 120;  // Seconds between the two SGP4 positions.

// Greenwich mean sidereal angle in radians (IAU 1982, as SGP4 expects).
inline double sidereal(double utc) {
  double t = (2440587.5 + utc / 86400 - 2451545.0) / 36525.0;
  double seconds = 67310.54841 + (876600.0 * 3600.0 + 8640184.812866) * t + 0.093104 * t * t - 6.2e-6 * t * t * t;
  double angle = fmod(seconds * 3.14159265358979323846 / 43200, 2 * 3.14159265358979323846);
  return angle < 0 ? angle + 2 * 3.14159265358979323846 : angle;
}

// Everything that is the same for every satellite in one frame.
struct Frame {
  double utc = 0;
  float cg = 1, sg = 0;                         // Earth's rotation (TEME to Earth-fixed).
  float obs[3] = {};                            // Observer, Earth-fixed km (WGS84).
  float east[3] = {}, north[3] = {}, up[3] = {};
  float sun[3] = {};                            // Unit vector to the Sun, TEME.
  bool sunValid = false;

  Frame(double utcNow, double latDeg, double lonDeg, double heightMetres, const float* sunTeme) {
    utc = utcNow;
    double g = sidereal(utcNow);
    cg = float(cos(g)); sg = float(sin(g));
    double lat = latDeg * 0.017453292519943295, lon = lonDeg * 0.017453292519943295;
    double e2 = 0.00669437999014, sl = sin(lat), cl = cos(lat), so = sin(lon), co = cos(lon);
    double n = 6378.137 / sqrt(1 - e2 * sl * sl), h = heightMetres / 1000;
    obs[0] = float((n + h) * cl * co); obs[1] = float((n + h) * cl * so); obs[2] = float((n * (1 - e2) + h) * sl);
    east[0] = float(-so); east[1] = float(co); east[2] = 0;
    north[0] = float(-sl * co); north[1] = float(-sl * so); north[2] = float(cl);
    up[0] = float(cl * co); up[1] = float(cl * so); up[2] = float(sl);
    if (sunTeme) { for (int i = 0; i < 3; i++) sun[i] = sunTeme[i]; sunValid = true; }
  }
};

// Where a satellite appears: unit direction (east, north, up), range in km,
// and whether it is in sunlight.
struct Look {
  float e, n, u, range;
  bool lit;
};

// sin and cos of a small angle (|a| < 0.7 radians here: at most 10 minutes of
// a 95-minute orbit) by Taylor series, to about 1e-7.
inline void smallSinCos(float a, float& s, float& c) {
  float a2 = a * a;
  s = a * (1 - a2 * (1.0f / 6 - a2 * (1.0f / 120 - a2 * (1.0f / 5040 - a2 * (1.0f / 362880)))));
  c = 1 - a2 * (0.5f - a2 * (1.0f / 24 - a2 * (1.0f / 720 - a2 * (1.0f / 40320 - a2 * (1.0f / 3628800)))));
}

// The satellite as seen from the observer now. False if the record is too
// old, or (with aboveOnly) the satellite is below the horizon.
// Position (TEME km) at utc, moved along the orbit from the record. False if
// the record is too old (or too far in the future) to trust.
inline bool positionAt(const Record& rec, double utc, float p[3]) {
  float dt = float(utc - double(rec.epoch));
  if (dt > MAX_EXTRAPOLATE_S || dt < -60) return false;
  float s, c;
  smallSinCos(rec.w * dt, s, c);
  const float grow = 1 + rec.k * dt;
  for (int i = 0; i < 3; i++) p[i] = (rec.r[i] * c + rec.q[i] * s) * grow;
  return true;
}

inline bool look(const Record& rec, const Frame& f, bool aboveOnly, Look& out) {
  float p[3];
  if (!positionAt(rec, f.utc, p)) return false;
  // Earth-fixed, relative to the observer.
  float d0 = f.cg * p[0] + f.sg * p[1] - f.obs[0];
  float d1 = -f.sg * p[0] + f.cg * p[1] - f.obs[1];
  float d2 = p[2] - f.obs[2];
  float u = d0 * f.up[0] + d1 * f.up[1] + d2 * f.up[2];
  if (aboveOnly && u < 0) return false;
  float e = d0 * f.east[0] + d1 * f.east[1];
  float n = d0 * f.north[0] + d1 * f.north[1] + d2 * f.north[2];
  float range = sqrtf(e * e + n * n + u * u);
  if (range < 1) return false;
  float inv = 1 / range;
  out.e = e * inv; out.n = n * inv; out.u = u * inv; out.range = range;
  // Earth's shadow as a cylinder (no penumbra): behind the Earth and within
  // one Earth radius of the Sun-Earth line.
  out.lit = true;
  if (f.sunValid) {
    float along = p[0] * f.sun[0] + p[1] * f.sun[1] + p[2] * f.sun[2];
    if (along < 0) {
      float x = p[0] - f.sun[0] * along, y = p[1] - f.sun[1] * along, z = p[2] - f.sun[2] * along;
      out.lit = x * x + y * y + z * z >= EARTH_RADIUS_KM * EARTH_RADIUS_KM;
    }
  }
  return true;
}

// What the screen reads: the records and names, filled by the background
// task. count is 0 while a new catalogue is being swapped in.
struct Store {
  Record* records = nullptr;
  char (*names)[NAME_LEN] = nullptr;
  volatile int count = 0;
};

// Index of the satellite with this catalogue number, trying hint first.
inline int findId(const Store& st, uint32_t id, int hint) {
  int n = st.count;
  if (hint >= 0 && hint < n && st.records[hint].id == id) return hint;
  for (int i = 0; i < n; i++)
    if (st.records[i].id == id) return i;
  return -1;
}

}  // namespace sat
