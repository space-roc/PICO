#pragma once
#include <math.h>

struct Vec3 {
  float x,y,z;
  Vec3 operator+(Vec3 b) const { return {x+b.x,y+b.y,z+b.z}; }
  Vec3 operator-(Vec3 b) const { return {x-b.x,y-b.y,z-b.z}; }
  Vec3 operator*(float s) const { return {x*s,y*s,z*s}; }
  float dot(Vec3 b) const { return x*b.x+y*b.y+z*b.z; }
  Vec3 cross(Vec3 b) const { return {y*b.z-z*b.y,z*b.x-x*b.z,x*b.y-y*b.x}; }
  float norm() const { return sqrtf(dot(*this)); }
  Vec3 unit() const { float n=norm(); return n>1e-6f ? *this*(1/n) : Vec3{0,0,0}; }
};

inline Vec3 rotateVector(Vec3 v,Vec3 axis,float angle) {
  float c=cosf(angle),s=sinf(angle);
  return v*c+axis.cross(v)*s+axis*(axis.dot(v)*(1-c));
}

// Learn the sensor's in-plane mounting angle while the display is upright.
// Keep this frame fixed afterwards: changing it on north alignment would hide roll.
struct ScreenFrame {
  Vec3 forward{0,0,1}, right{-1,0,0}, up{0,1,0};
  bool calibrate(Vec3 acceleration,Vec3 outwardNormal) {
    if(acceleration.norm()<0.5f || outwardNormal.norm()<0.5f) return false;
    Vec3 f=outwardNormal.unit(), gravity=acceleration.unit();
    // Calibration must be approximately vertical, not lying flat or tilted far.
    if(fabsf(gravity.dot(f))>0.25f) return false;
    Vec3 u=(gravity-f*gravity.dot(f)).unit();
    forward=f; up=u; right=forward.cross(up).unit();
    return true;
  }
};

// World east, north and up expressed in sensor coordinates. Unlike project 16,
// retain all three axes, so yaw changes move celestial objects across the view.
struct Pointing {
  Vec3 east{1,0,0},north{0,0,-1},up{0,1,0};
  bool aligned=false;
  bool alignNorth(Vec3 acceleration,Vec3 screenForward) {
    if(acceleration.norm()<0.5f) return false;
    Vec3 vertical=acceleration.unit();
    Vec3 horizontal=screenForward-vertical*screenForward.dot(vertical);
    if(horizontal.norm()<0.25f) return false; // Cannot find azimuth near zenith/nadir.
    up=vertical; north=horizontal.unit(); east=north.cross(up).unit();
    aligned=true; return true;
  }
  void update(Vec3 acceleration,Vec3 gyroRadians,float dt) {
    float speed=gyroRadians.norm();
    if(speed>1e-6f) {
      Vec3 axis=gyroRadians*(1/speed);
      east=rotateVector(east,axis,-speed*dt);
      north=rotateVector(north,axis,-speed*dt);
      up=rotateVector(up,axis,-speed*dt);
    }
    float g=acceleration.norm();
    if(g>0.85f && g<1.15f) {
      Vec3 measured=acceleration.unit(),axis=up.cross(measured);
      float sine=axis.norm();
      if(sine>1e-6f) {
        float angle=atan2f(sine,up.dot(measured))*dt/(1.5f+dt);
        axis=axis*(1/sine);
        east=rotateVector(east,axis,angle);
        up=rotateVector(up,axis,angle);
      }
    }
    up=up.unit(); east=(east-up*east.dot(up)).unit(); north=up.cross(east).unit();
  }
  Vec3 direction(float azimuthDeg,float altitudeDeg) const {
    constexpr float r=0.0174532925199433f;
    float az=azimuthDeg*r,alt=altitudeDeg*r;
    return east*(sinf(az)*cosf(alt))+north*(cosf(az)*cosf(alt))+up*sinf(alt);
  }
};

// Stereographic projection stays finite at a 180-degree circular diameter.
inline float projectionScale(float fovDegrees,float radius) {
  return radius/tanf(fovDegrees*0.0174532925199433f/4);
}
inline Vec3 viewingRay(float x,float y,float scale,Vec3 forward,Vec3 right,Vec3 up) {
  float u=x/scale,v=-y/scale;
  return forward*(1-u*u-v*v)+right*(2*u)+up*(2*v);
}
inline bool projectDirection(Vec3 v,Vec3 forward,Vec3 right,Vec3 screenUp,
                             float scale,float radius,float &x,float &y) {
  float denominator=v.norm()+v.dot(forward);
  if(denominator<=0.000001f) return false;
  x=scale*v.dot(right)/denominator; y=-scale*v.dot(screenUp)/denominator;
  return x*x+y*y<=radius*radius+0.01f;
}
