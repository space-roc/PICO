#include <assert.h>
#include <stdio.h>
#include "Pointing.h"
#include "SkyPositions.h"
#include "TrackerConfig.h"

static bool close(float a,float b,float tolerance=0.001f) {return fabsf(a-b)<tolerance;}
static void same(Vec3 a,Vec3 b,float tolerance=0.001f) {assert((a-b).norm()<tolerance);}
int main() {
  constexpr float pi=3.14159265358979323846f;
  const Vec3 SCREEN_FORWARD{0,0,-1}, SCREEN_RIGHT{1,0,0}, SCREEN_UP{0,1,0};
  Pointing p;
  assert(p.alignNorth({0,1,0},SCREEN_FORWARD));
  same(p.direction(0,0),SCREEN_FORWARD);
  same(p.direction(90,0),SCREEN_RIGHT);
  same(p.direction(0,90),SCREEN_UP);
  assert(!p.alignNorth({0,0,-1},SCREEN_FORWARD));
  assert(!p.alignNorth({0,0,0},SCREEN_FORWARD));
  float x,y;
  assert(projectDirection(p.direction(0,0),SCREEN_FORWARD,SCREEN_RIGHT,SCREEN_UP,230,194,x,y));
  assert(close(x,0) && close(y,0));
  assert(projectDirection(p.direction(10,10),SCREEN_FORWARD,SCREEN_RIGHT,SCREEN_UP,230,194,x,y));
  assert(x>0 && y<0);
  assert(!projectDirection(p.direction(180,0),SCREEN_FORWARD,SCREEN_RIGHT,SCREEN_UP,230,194,x,y));
  assert(!projectDirection(p.direction(70,0),SCREEN_FORWARD,SCREEN_RIGHT,SCREEN_UP,230,194,x,y));
  // Turn the view east: the east object comes to centre, north exits left.
  for(int i=0;i<200;i++) p.update({0,1,0},{0,-pi/4,0},0.01f);
  same(p.direction(90,0),SCREEN_FORWARD);
  // Tilt upward 90 degrees: zenith comes to centre without Euler singularity.
  p.alignNorth({0,1,0},SCREEN_FORWARD);
  p.update({0,0,0},{pi/2,0,0},1);
  same(p.up,SCREEN_FORWARD);
  assert(projectDirection(p.direction(0,90),SCREEN_FORWARD,SCREEN_RIGHT,SCREEN_UP,230,194,x,y));
  assert(fabsf(x)<0.01f && fabsf(y)<0.01f);
  // Long combined-axis path must retain an orthonormal world basis.
  p.alignNorth({0,1,0},SCREEN_FORWARD);
  for(int i=0;i<20000;i++) p.update({0,0,0},{0.2f,0.13f,-0.17f},0.005f);
  assert(close(p.up.norm(),1) && close(p.north.norm(),1) && close(p.east.norm(),1));
  assert(close(p.up.dot(p.north),0) && close(p.east.dot(p.north),0));
  same(p.east.cross(p.north),p.up);
  // Gentle gravity correction converges after a tilt; yaw remains relative.
  p.alignNorth({0,1,0},SCREEN_FORWARD);
  for(int i=0;i<3000;i++) p.update({0,0.8660254f,-0.5f},{0,0,0},0.01f);
  same(p.up,{0,0.8660254f,-0.5f},0.002f);
  assert(close(SCREEN_RIGHT.cross(SCREEN_UP).dot(SCREEN_FORWARD),-1));

  // Real mounting regression: 45-degree in-plane IMU, outward normal +Z.
  ScreenFrame screen;
  const Vec3 level{0.70710678f,0.70710678f,0};
  assert(screen.calibrate(level,{0,0,1}));
  assert(close(screen.right.dot(level),0)); // Level horizon must be horizontal.
  assert(close(screen.up.dot(level),1));   // Sky is above, ground below.
  same(screen.right.cross(screen.up),screen.forward*(-1));
  assert(!screen.calibrate({0,0,1},{0,0,1})); // Reject lying flat.
  Pointing mounted;
  assert(mounted.alignNorth(level,screen.forward));
  // Physically aim up 30 degrees: positive rotation about screen-right.
  mounted.update({0,0,0},screen.right*(pi/6),1);
  assert(close(screen.forward.dot(mounted.up),0.5f));
  assert(projectDirection(mounted.direction(0,30),screen.forward,screen.right,screen.up,230,194,x,y));
  assert(fabsf(x)<0.01f && fabsf(y)<0.01f);
  mounted.alignNorth(level,screen.forward);
  mounted.update({0,0,0},screen.right*(-pi/6),1);
  assert(close(screen.forward.dot(mounted.up),-0.5f));
  // Turning east still increases azimuth with the corrected screen frame.
  mounted.alignNorth(level,screen.forward);
  mounted.update({0,0,0},screen.up*(-pi/2),1);
  same(mounted.direction(90,0),screen.forward);

  SkyPositions sky;
  // 2026-06-21 12:00 UTC: northern solstice Sun near meridian at user's site.
  assert(sky.update(1782043200,54,-1.2,0));
  for(auto b:sky.bodies) {assert(b.valid);assert(b.azimuth>=0 && b.azimuth<360);assert(b.altitude>=-90 && b.altitude<=90);}
  assert(sky.bodies[0].altitude>59 && sky.bodies[0].altitude<60);
  assert(sky.bodies[0].azimuth>175 && sky.bodies[0].azimuth<182);
  double sunAlt=sky.bodies[0].altitude;
  assert(sky.update(1782043200,54,178.8,0));
  assert(sky.bodies[0].altitude<0 && sky.bodies[0].altitude<sunAlt-60);
  assert(!sky.update(1782043200,91,0,0));
  for(auto b:sky.bodies) assert(!b.valid);
  assert(!sky.update(0,54,-1.2,0));
  puts("PASS: pointing, projection, drift math, astronomical sanity checks and invalid inputs");
}

