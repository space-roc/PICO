#pragma once
#include "Orbit.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include <stdio.h>

// Bounded, in-place CSV parser: supports quoted fields and doubled quotes.
inline int csvFields(char* line,char** fields,int capacity) {
    char *read=line,*write=line; int count=0;
    for(;;) {
        if(count==capacity) return -1;
        fields[count++]=write;
        if(*read=='"') {
            ++read; bool closed=false;
            while(*read) {
                if(*read=='"') {++read;if(*read=='"'){*write++=*read++;continue;}closed=true;break;}
                *write++=*read++;
            }
            if(!closed || (*read && *read!=',' && *read!='\r' && *read!='\n')) return -1;
        } else {
            while(*read && *read!=',' && *read!='\r' && *read!='\n') {
                if(*read=='"') return -1;
                *write++=*read++;
            }
        }
        bool more=*read==',';
        if(more) ++read;
        *write++=0;
        if(!more) return count;
    }
}
inline bool csvNumber(const char* text,double& value) {
    if(!*text) return false;
    char* end; value=strtod(text,&end);
    return end!=text && *end==0 && isfinite(value);
}
inline bool epochSeconds(const char* text,double& utc) {
    int y,m,d,h,minute,used=0; double sec;
    if(sscanf(text,"%d-%d-%dT%d:%d:%lf%n",&y,&m,&d,&h,&minute,&sec,&used)!=6) return false;
    if(text[used]=='Z') ++used;
    if(text[used] || y<1957 || y>2099 || m<1 || m>12 || h<0 || h>23 || minute<0 || minute>59 || !isfinite(sec) || sec<0 || sec>=60) return false;
    const int days[]={31,28,31,30,31,30,31,31,30,31,30,31};
    int maxDay=days[m-1]+(m==2 && y%4==0 && (y%100!=0 || y%400==0));
    if(d<1 || d>maxDay) return false;
    int yy=y-(m<=2),era=yy/400,yoe=yy-era*400;
    int doy=(153*(m+(m>2?-3:9))+2)/5+d-1;
    int total=era*146097+yoe*365+yoe/4-yoe/100+doy-719468;
    utc=double(total)*86400+h*3600+minute*60+sec; return true;
}
struct CatalogCsv {
    enum {NAME,ID,EPOCH,MOTION,ECC,INC,RAAN,ARG,ANOM,BSTAR,NDOT,NDDOT,FIELDS};
    int columns[FIELDS],count=0;
    bool header(char* line) {
        const char* names[]={"OBJECT_NAME","NORAD_CAT_ID","EPOCH","MEAN_MOTION","ECCENTRICITY","INCLINATION","RA_OF_ASC_NODE","ARG_OF_PERICENTER","MEAN_ANOMALY","BSTAR","MEAN_MOTION_DOT","MEAN_MOTION_DDOT"};
        char* f[40]; count=csvFields(line,f,40);
        if(count<12) return false;
        for(int i=0;i<FIELDS;i++) {columns[i]=-1;for(int j=0;j<count;j++)if(!strcmp(names[i],f[j]))columns[i]=j;if(columns[i]<0)return false;}
        return true;
    }
    bool row(char* line,OrbitElements& e,bool starlinkOnly=true) const {
        char* f[40]; int n=csvFields(line,f,40);
        if(n!=count || count<12) return false;
        e={};
        const char* name=f[columns[NAME]];
        if(!*name || strlen(name)>=sizeof(e.name) || (starlinkOnly && strncmp(name,"STARLINK-",9)!=0)) return false;
        strcpy(e.name,name);
        double id;
        if(!csvNumber(f[columns[ID]],id) || id<1 || id>999999999 || floor(id)!=id) return false;
        e.id=(uint32_t)id;
        if(!epochSeconds(f[columns[EPOCH]],e.epoch)) return false;
        double* values[]={&e.meanMotion,&e.eccentricity,&e.inclination,&e.raan,&e.argument,&e.anomaly,&e.bstar,&e.ndot,&e.nddot};
        for(int i=0;i<9;i++) if(!csvNumber(f[columns[MOTION+i]],*values[i])) return false;
        return e.meanMotion>0 && e.meanMotion<20 && e.eccentricity>=0 && e.eccentricity<1 &&
            e.inclination>=0 && e.inclination<=180 && e.raan>=0 && e.raan<360 &&
            e.argument>=0 && e.argument<360 && e.anomaly>=0 && e.anomaly<360;
    }
};
