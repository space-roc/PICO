#pragma once
#include <math.h>

namespace satgeo {
constexpr double kPi=3.14159265358979323846, kRadians=kPi/180;
struct Vector {
    double x,y,z;
    Vector operator-(Vector b)const{return{x-b.x,y-b.y,z-b.z};}
    Vector operator*(double k)const{return{x*k,y*k,z*k};}
    double dot(Vector b)const{return x*b.x+y*b.y+z*b.z;}
    double norm()const{return sqrt(dot(*this));}
};
inline double sidereal(double utc) {
    double t=(2440587.5+utc/86400-2451545.0)/36525.0;
    double seconds=67310.54841+(876600.0*3600.0+8640184.812866)*t+0.093104*t*t-6.2e-6*t*t*t;
    double angle=fmod(seconds*kPi/43200,2*kPi);return angle<0?angle+2*kPi:angle;
}
inline Vector temeToEarth(Vector r,double utc) {
    double a=sidereal(utc),c=cos(a),s=sin(a);
    return {c*r.x+s*r.y,-s*r.x+c*r.y,r.z};
}
inline Vector observer(double lat,double lon,double height) {
    lat*=kRadians;lon*=kRadians;double e2=0.00669437999014;
    double n=6378.137/sqrt(1-e2*sin(lat)*sin(lat)); height/=1000;
    return{(n+height)*cos(lat)*cos(lon),(n+height)*cos(lat)*sin(lon),(n*(1-e2)+height)*sin(lat)};
}
inline Vector topocentric(Vector ecef,double lat,double lon,double height) {
    Vector d=ecef-observer(lat,lon,height);lat*=kRadians;lon*=kRadians;
    return{-sin(lon)*d.x+cos(lon)*d.y,
      -sin(lat)*cos(lon)*d.x-sin(lat)*sin(lon)*d.y+cos(lat)*d.z,
      cos(lat)*cos(lon)*d.x+cos(lat)*sin(lon)*d.y+sin(lat)*d.z}; // east,north,up km
}
// Conservative cylindrical shadow approximation; not a visibility/brightness model.
inline bool inShadow(Vector satellite,Vector sunUnit) {
    double along=satellite.dot(sunUnit);
    return along<0 && (satellite-sunUnit*along).norm()<6378.137;
}
}

