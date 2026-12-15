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
};
