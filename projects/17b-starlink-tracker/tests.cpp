#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <initializer_list>
#include "CatalogCsv.h"
#include "SatelliteGeometry.h"
#include "Pointing.h"
#include "CatalogSweep.h"
#include "SatelliteColours.h"
static bool near(double a,double b,double tolerance){return fabs(a-b)<tolerance;}
int main(int argc,char** argv) {
    // Actual angular boundaries and inverse horizon rays agree at all zooms,
    // including 180 degrees, where the old perspective projection was singular.
    for(float fov : {22.5f,45.0f,90.0f,180.0f}) {
        float scale=projectionScale(fov,194),x,y;
        assert(isfinite(scale));
        Vec3 forward{0,0,1},right{1,0,0},up{0,1,0};
        assert(projectDirection(forward,forward,right,up,scale,194,x,y));
        assert(near(x,0,1e-5) && near(y,0,1e-5));
        for(float bearing : {0.0f,0.7f,1.57f,3.0f}) {
            float angle=fov*0.0174532925199433f/2;
            Vec3 edge{cosf(bearing)*sinf(angle),sinf(bearing)*sinf(angle),cosf(angle)};
            assert(projectDirection(edge,forward,right,up,scale,194,x,y));
            assert(near(sqrtf(x*x+y*y),194,0.002));
            assert((viewingRay(x,y,scale,forward,right,up).unit()-edge).norm()<1e-5);
            angle+=0.001f;
            Vec3 outside{cosf(bearing)*sinf(angle),sinf(bearing)*sinf(angle),cosf(angle)};
            assert(!projectDirection(outside,forward,right,up,scale,194,x,y));
        }
        assert(!projectDirection({0,0,-1},forward,right,up,scale,194,x,y));
    }
    assert(satelliteColour(0,false,0)==satelliteRgb(96,8,24));
    assert(satelliteColour(1,true,0)==0xffff);
    assert(satelliteColour(sinf(0.785398163f),false,0)==satelliteRgb(176,132,140));
    assert(satelliteColour(0.5f,false,0)==satelliteColour(0.5f,true,0));
    assert(satelliteColour(-0.5f,true,0)==SAT_DARK_BLUE);
    assert(satelliteColour(-0.5f,false,0)==SAT_DIM_YELLOW);
    assert(satelliteColour(1,false,3)==SAT_OLD_PURPLE);
    // Initial discovery must visit every object before any refresh work starts.
    CatalogSweep sweep;sweep.reset(20000);
    assert(sweep.ready(1000,10));sweep.start(1000);
    for(int i=0;i<20000;i++)assert(sweep.next()==i);
    assert(sweep.next()==-1 && sweep.passes==0);
    sweep.finish(1015);
    assert(sweep.passes==1 && !sweep.ready(1024.9,10));
    assert(sweep.ready(1025,10));sweep.start(1025);
    for(int i=0;i<20000;i++)assert(sweep.next()==i);
    sweep.finish(1040);
    assert(sweep.passes==2 && sweep.ready(1000,10)); // Clock moved backwards.
    sweep.reset(0);assert(!sweep.ready(2000,10));
    sweep.reset(1);assert(sweep.ready(2000,10));sweep.start(2000);
    assert(sweep.next()==0 && sweep.next()==-1);
    char header[]="OBJECT_NAME,NORAD_CAT_ID,EPOCH,MEAN_MOTION,ECCENTRICITY,INCLINATION,RA_OF_ASC_NODE,ARG_OF_PERICENTER,MEAN_ANOMALY,BSTAR,MEAN_MOTION_DOT,MEAN_MOTION_DDOT";
    CatalogCsv csv;assert(csv.header(header));OrbitElements e;
    // Vallado's Vanguard verification case, expressed as CSV rather than TLE.
    char row[]="\"STARLINK-TEST\",100005,2000-06-27T18:50:19.733568,10.82419157,0.1859667,34.2682,348.7242,331.7664,19.3264,0.000028098,0.00000023,0";
    assert(csv.row(row,e));assert(e.id==100005);
    void* state=malloc(orbitStateSize());assert(state && orbitInit(&e,state));
    double r[3],v[3];assert(orbitPropagate(state,e.epoch,r,v));
    assert(near(r[0],7022.46529266,0.001));assert(near(r[1],-1400.08296755,0.001));assert(near(r[2],0.03995155,0.001));
    assert(orbitPropagate(state,e.epoch+360*60,r,v));
    assert(near(r[0],-7154.03120202,0.002));assert(near(r[1],-3783.17682504,0.002));assert(near(r[2],-3536.19412294,0.002));
    free(state);
    double utc;assert(epochSeconds("1970-01-01T00:00:00",utc) && utc==0);
    assert(epochSeconds("2024-02-29T12:00:00.125Z",utc));
    assert(!epochSeconds("2025-02-29T12:00:00",utc));assert(!epochSeconds("2026-01-01T12:00:00oops",utc));
    char quoted[]="\"A,B\",\"C\"\"D\",E";char* fields[4];assert(csvFields(quoted,fields,4)==3);
    assert(!strcmp(fields[0],"A,B") && !strcmp(fields[1],"C\"D"));
    char invalid[]="STARLINK-X,123456,2026-01-01T00:00:00,15,nan,53,30,40,50,0,0,0";assert(!csv.row(invalid,e));
    char shortRow[]="STARLINK-X,123456";assert(!csv.row(shortRow,e));
    using namespace satgeo;
    Vector obs=observer(0,0,0);assert(near(obs.x,6378.137,1e-6));
    Vector enu=topocentric({obs.x+550,0,0},0,0,0);assert(near(enu.z,550,1e-6));assert(near(enu.x,0,1e-6));
    enu=topocentric({obs.x,100,0},0,0,0);assert(near(enu.x,100,1e-6));
    double a=sidereal(946728000);assert(near(a*180/kPi,280.460618375,1e-5));
    double jd=2440587.5+1794000000.0/86400,d=jd-2451545,t=d/36525;
    double reference=fmod(280.46061837+360.98564736629*d+0.000387933*t*t-t*t*t/38710000,360);
    assert(near(sidereal(1794000000)*180/kPi,reference,1e-5));
    assert(inShadow({-7000,0,0},{1,0,0}));assert(!inShadow({7000,0,0},{1,0,0}));assert(!inShadow({-7000,7000,0},{1,0,0}));
    ScreenFrame screen;assert(screen.calibrate({0.70710678f,0.70710678f,0},{0,0,1}));
    assert(fabs(screen.right.dot(screen.up))<1e-6);
    // Optional real CSV: validate every row, no network access from tests.
    if(argc>1) {
        FILE* file=fopen(argv[1],"rb");assert(file);char line[512];assert(fgets(line,sizeof(line),file));
        CatalogCsv real;assert(real.header(line));unsigned count=0;
        while(fgets(line,sizeof(line),file)){assert(real.row(line,e));count++;}fclose(file);assert(count);
        printf("Validated %u real catalogue rows\n",count);
    }
    puts("PASS: reference SGP4 vectors, CSV, UTC, ECEF/ENU, shadow and calibrated screen frame");
}


