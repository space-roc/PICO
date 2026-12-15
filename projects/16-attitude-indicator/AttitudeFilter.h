#pragma once
#include <math.h>

struct Vec3 {
  float x, y, z;
  Vec3 operator+(Vec3 b) const { return {x+b.x,y+b.y,z+b.z}; }
  Vec3 operator-(Vec3 b) const { return {x-b.x,y-b.y,z-b.z}; }
  Vec3 operator*(float s) const { return {x*s,y*s,z*s}; }
  float dot(Vec3 b) const { return x*b.x+y*b.y+z*b.z; }
  Vec3 cross(Vec3 b) const { return {y*b.z-z*b.y,z*b.x-x*b.z,x*b.y-y*b.x}; }
  float norm() const { return sqrtf(dot(*this)); }
  Vec3 unit() const { float n=norm(); return n>0.00001f ? *this*(1/n) : Vec3{0,0,1}; }
};

// Track the vertical in sensor coordinates: no Euler-angle integration singularity.
struct AttitudeFilter {
  Vec3 up{0,0,1}, forward{0,0,1}, right{1,0,0}, down{0,1,0};
  void cage(Vec3 acceleration) {
    up=acceleration.unit(); down=up*(-1);
    Vec3 normal{0,0,1}; // Sensor Z is nominally perpendicular to the screen.
    if (fabsf(normal.dot(up))>0.9f) normal={1,0,0};
    forward=(normal-up*normal.dot(up)).unit();
    right=down.cross(forward).unit();
  }
  void update(Vec3 acceleration, Vec3 radiansPerSecond, float dt) {
    up=(up + up.cross(radiansPerSecond)*dt).unit();
    float g=acceleration.norm();
    // Reject obvious translation/shaking; sustained acceleration can still fool an IMU.
    if (g>0.85f && g<1.15f) {
      float weight=dt/(1.5f+dt);
      up=(up*(1-weight)+acceleration.unit()*weight).unit();
    }
  }
  float pitch() const { return asinf(fmaxf(-1,fminf(1,up.dot(forward))))*57.2957795f; }
  float roll() const { return atan2f(-up.dot(right),-up.dot(down))*57.2957795f; }
};
