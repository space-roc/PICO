#include "Orbit.h"
#include "SGP4.h"
#include <string.h>
#include <math.h>

size_t orbitStateSize(void) {return sizeof(ElsetRec);}
int orbitInit(const OrbitElements* e,void* state) {
    ElsetRec* s=(ElsetRec*)state;
    memset(s,0,sizeof(*s));
    s->whichconst=wgs72;
    double jd=2440587.5+e->epoch/86400.0;
    s->jdsatepoch=floor(jd); s->jdsatepochF=jd-floor(jd);
    s->bstar=e->bstar; s->ecco=e->eccentricity;
    s->inclo=e->inclination*deg2rad; s->nodeo=e->raan*deg2rad;
    s->argpo=e->argument*deg2rad; s->mo=e->anomaly*deg2rad;
    const double units=1440.0/twopi;
    s->no_kozai=e->meanMotion/units;
    s->ndot=e->ndot/(units*1440.0); s->nddot=e->nddot/(units*1440.0*1440.0);
    // Numerical ID stays in our 32-bit field: SGP4 dynamics do not use satid[6].
    return sgp4init('i',s) && s->error==0;
}
int orbitPropagate(void* state,double utc,double r[3],double v[3]) {
    ElsetRec* s=(ElsetRec*)state;
    double minutes=((2440587.5-s->jdsatepoch)+utc/86400.0-s->jdsatepochF)*1440.0;
    return sgp4(s,minutes,r,v) && s->error==0 && isfinite(r[0]) && isfinite(r[1]) && isfinite(r[2]);
}
