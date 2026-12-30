#pragma once
#include <math.h>
#include <time.h>
#include "astronomy.h"

// Horizontal coordinates: azimuth clockwise from true north; altitude above
// the astronomical horizon. Observer longitude is positive east of Greenwich.
struct SkyPosition {
  const char* name;
  astro_body_t body;
  double azimuth=0, altitude=0;
  bool valid=false;
};

class SkyPositions {
public:
  SkyPosition bodies[9] = {
    {"SUN",BODY_SUN}, {"MOON",BODY_MOON}, {"MERCURY",BODY_MERCURY},
    {"VENUS",BODY_VENUS}, {"MARS",BODY_MARS}, {"JUPITER",BODY_JUPITER},
    {"SATURN",BODY_SATURN}, {"URANUS",BODY_URANUS}, {"NEPTUNE",BODY_NEPTUNE}
  };

  bool update(time_t utcSeconds,double latitude,double longitude,double heightMetres) {
    for(auto &b : bodies) b.valid=false;
    if(!isfinite(latitude) || !isfinite(longitude) || !isfinite(heightMetres) ||
       latitude < -90 || latitude > 90 || longitude < -180 || longitude > 180 ||
       utcSeconds < 1577836800) return false;
    tm utc{};
#ifdef _WIN32
    if(gmtime_s(&utc,&utcSeconds)!=0) return false;
#else
    if(!gmtime_r(&utcSeconds,&utc)) return false;
#endif
    astro_time_t time=Astronomy_MakeTime(utc.tm_year+1900,utc.tm_mon+1,
      utc.tm_mday,utc.tm_hour,utc.tm_min,utc.tm_sec);
    astro_observer_t observer=Astronomy_MakeObserver(latitude,longitude,heightMetres);
    bool allValid=true;
    for(auto &b : bodies) {
      // Topocentric coordinates include the Moon's significant parallax.
      auto eq=Astronomy_Equator(b.body,&time,observer,EQUATOR_OF_DATE,ABERRATION);
      if(eq.status!=ASTRO_SUCCESS) {allValid=false;continue;}
      auto hor=Astronomy_Horizon(&time,observer,eq.ra,eq.dec,REFRACTION_NORMAL);
      b.azimuth=hor.azimuth; b.altitude=hor.altitude;
      b.valid=isfinite(b.azimuth) && isfinite(b.altitude);
      allValid=allValid && b.valid;
    }
    return allValid;
  }

  // Added for the LCARS sky screen: the rotation from J2000 equatorial
  // directions (stars) to east, north, up for this time and place, as a 3 x 3
  // matrix by rows. Precession and nutation are included; refraction is not.
  static bool starMatrix(time_t utcSeconds,double latitude,double longitude,double heightMetres,float out[9]) {
    if(utcSeconds < 1577836800) return false;
    tm utc{};
#ifdef _WIN32
    if(gmtime_s(&utc,&utcSeconds)!=0) return false;
#else
    if(!gmtime_r(&utcSeconds,&utc)) return false;
#endif
    astro_time_t time=Astronomy_MakeTime(utc.tm_year+1900,utc.tm_mon+1,
      utc.tm_mday,utc.tm_hour,utc.tm_min,utc.tm_sec);
    astro_observer_t observer=Astronomy_MakeObserver(latitude,longitude,heightMetres);
    astro_rotation_t r=Astronomy_Rotation_EQJ_HOR(&time,observer);
    if(r.status!=ASTRO_SUCCESS) return false;
    // Astronomy Engine: target[i] = sum over j of rot[j][i] * v[j], with the
    // horizontal frame x = north, y = west, z = zenith.
    for(int j=0;j<3;j++) {
      out[0+j]=float(-r.rot[j][1]);  // East = -west.
      out[3+j]=float(r.rot[j][0]);   // North.
      out[6+j]=float(r.rot[j][2]);   // Up.
    }
    return true;
  }

  // Added for the Starlink screen: unit vector from the Earth to the Sun in
  // the equator-of-date frame, used as TEME (they differ by under a
  // thousandth of a degree, far below what the shadow test needs).
  static bool sunTeme(time_t utcSeconds,float out[3]) {
    if(utcSeconds < 1577836800) return false;
    astro_time_t t=Astronomy_TimeFromDays((double(utcSeconds)-946728000.0)/86400.0);
    astro_vector_t s=Astronomy_GeoVector(BODY_SUN,t,NO_ABERRATION);
    if(s.status!=ASTRO_SUCCESS) return false;
    astro_rotation_t rot=Astronomy_Rotation_EQJ_EQD(&t);
    if(rot.status!=ASTRO_SUCCESS) return false;
    astro_vector_t r=Astronomy_RotateVector(rot,s);
    double n=sqrt(r.x*r.x+r.y*r.y+r.z*r.z);
    if(r.status!=ASTRO_SUCCESS || !(n>0)) return false;
    out[0]=float(r.x/n); out[1]=float(r.y/n); out[2]=float(r.z/n);
    return true;
  }
};
