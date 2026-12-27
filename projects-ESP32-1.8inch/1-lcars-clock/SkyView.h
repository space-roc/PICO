#pragma once
#include <math.h>
#include <string.h>

// Sky view geometry with no Arduino dependency, so tests.cpp can run it.
//
// The board has no motion sensor, so the view is aimed by hand: a centre
// direction (azimuth clockwise from true north, altitude above the horizon)
// and a field of view across the round display. The projection is azimuthal
// equidistant: distance from the screen centre is proportional to the angle
// from the view centre, so a 180-degree view centred on the zenith shows the
// whole sky with the horizon round the edge. Screen-up points towards the
// zenith (or, looking straight up, towards the horizon opposite the azimuth).
namespace sky {

constexpr float DEG = 0.0174532925f;
constexpr float FOV_MIN = 5, FOV_MAX = 180;
constexpr float FOV_STEP = 1.25f;  // Zoom factor per knob click.

struct V3 {
  float x, y, z;  // East, north, up.
  V3 operator+(V3 b) const { return {x + b.x, y + b.y, z + b.z}; }
  V3 operator*(float s) const { return {x * s, y * s, z * s}; }
  float dot(V3 b) const { return x * b.x + y * b.y + z * b.z; }
  V3 cross(V3 b) const { return {y * b.z - z * b.y, z * b.x - x * b.z, x * b.y - y * b.x}; }
};

inline V3 direction(float azDeg, float altDeg) {
  float az = azDeg * DEG, alt = altDeg * DEG;
  return {sinf(az) * cosf(alt), cosf(az) * cosf(alt), sinf(alt)};
}

// 1 / x for x > 0 using only multiplies: float division is a slow software
// routine on the ESP32-S3. Three Newton steps give about 1e-7 relative error.
inline float fastRecip(float x) {
  uint32_t i;
  float y;
  __builtin_memcpy(&i, &x, sizeof i);  // Inlined even when builtins are off.
  i = 0x7EF311C7u - i;
  __builtin_memcpy(&y, &i, sizeof y);
  y *= 2 - x * y;
  y *= 2 - x * y;
  y *= 2 - x * y;
  return y;
}

// atan2 to about 1e-5 radians using only multiplies (the library version,
// and division, are slow on the ESP32). Used for the sky grid.
inline float fastAtan2(float y, float x) {
  float ax = fabsf(x), ay = fabsf(y);
  float hi = ax > ay ? ax : ay, lo = ax > ay ? ay : ax;
  if (hi == 0) return 0;
  float a = lo * fastRecip(hi), s = a * a;
  float r = (((((-0.01172120f * s + 0.05265332f) * s - 0.11643287f) * s + 0.19354346f) * s - 0.33262347f) * s +
             0.99997726f) * a;
  if (ay > ax) r = 1.57079633f - r;
  if (x < 0) r = 3.14159265f - r;
  return y < 0 ? -r : r;
}

inline float wrapAzimuth(float az) {
  az = fmodf(az, 360.0f);
  return az < 0 ? az + 360.0f : az;
}

// One click of the knob: positive steps zoom in, negative zoom out.
inline float zoom(float fov, int steps) {
  fov *= powf(FOV_STEP, float(-steps));
  return fov < FOV_MIN ? FOV_MIN : (fov > FOV_MAX ? FOV_MAX : fov);
}

// Manual mode: drag the sky by (dx, dy) screen pixels, so what was under the
// finger follows it. Dragging right looks further left (lower azimuth);
// dragging down looks higher. Near the zenith, sideways drags turn the
// picture instead (capped so it does not spin wildly).
inline void pan(float& azDeg, float& altDeg, float fovDeg, float dx, float dy, float radiusPx) {
  float degPerPx = fovDeg / 2 / radiusPx;
  altDeg += dy * degPerPx;
  altDeg = altDeg > 90 ? 90 : (altDeg < -90 ? -90 : altDeg);
  float c = cosf(altDeg * DEG);
  azDeg = wrapAzimuth(azDeg - dx * degPerPx / (c < 0.25f ? 0.25f : c));
}

// 0 for the whole sky, 1 fully zoomed in (logarithmic), for the zoom gauge.
inline float zoomFraction(float fov) {
  return logf(FOV_MAX / fov) / logf(FOV_MAX / FOV_MIN);
}

struct View {
  V3 centre, up, right;
  float halfFov;     // Radians from the centre to the edge of the view.
  float radius;      // Pixels from the centre to the edge of the view.

  View(float azDeg, float altDeg, float fovDeg, float radiusPx) {
    centre = direction(azDeg, altDeg);
    up = direction(azDeg, altDeg + 90);  // Towards the zenith over the top.
    right = centre.cross(up);
    halfFov = fovDeg * DEG / 2;
    radius = radiusPx;
  }

  float radiansPerPixel() const { return halfFov / radius; }

  // Screen offset (x right, y down, pixels from the centre) of a unit
  // direction vector (east, north, up), if it is within maxTheta radians of
  // the view centre. Beyond the view's edge the offset is past the radius:
  // used to draw lines that leave the window.
  bool projectVector(V3 v, float& x, float& y, float maxTheta) const {
    float c = v.dot(centre);
    c = c > 1 ? 1 : (c < -1 ? -1 : c);
    float theta = acosf(c);
    if (theta > maxTheta) return false;
    float k = theta > 1e-6f ? theta / sinf(theta) : 1.0f;
    float scale = k / radiansPerPixel();
    x = v.dot(right) * scale;
    y = -v.dot(up) * scale;
    return true;
  }

  // Screen offset of a sky direction; false if it is outside the view.
  bool project(float azDeg, float altDeg, float& x, float& y) const {
    // The tolerance keeps the horizon of the whole-sky view.
    return projectVector(direction(azDeg, altDeg), x, y, halfFov + 1e-4f);
  }

  // Sky direction at a screen offset. Returns false past the edge of the view.
  bool unproject(float x, float y, float& azDeg, float& altDeg) const {
    float rho = sqrtf(x * x + y * y);
    if (rho > radius + 0.5f) return false;
    float theta = rho * radiansPerPixel();
    V3 v = centre;
    if (rho > 1e-6f) v = centre * cosf(theta) + (right * (x / rho) + up * (-y / rho)) * sinf(theta);
    float z = v.z > 1 ? 1 : (v.z < -1 ? -1 : v.z);
    altDeg = asinf(z) / DEG;
    azDeg = wrapAzimuth(atan2f(v.x, v.y) / DEG);
    return true;
  }

  // Up component (sine of altitude) at a screen offset; for drawing the
  // horizon and altitude circles a pixel at a time.
  float upAt(float x, float y) const {
    float rho = sqrtf(x * x + y * y);
    if (rho < 1e-6f) return centre.z;
    float theta = rho * radiansPerPixel();
    return centre.z * cosf(theta) + (right.z * (x / rho) - up.z * (y / rho)) * sinf(theta);
  }
};

}  // namespace sky
