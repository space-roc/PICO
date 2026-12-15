#pragma once
#include <Arduino.h>
#include <sys/time.h>
#include <LittleFS.h>
#include <HTTPClient.h>
#include <NetworkClientSecure.h>
#include <WiFi.h>
#include <Preferences.h>
#include <esp_heap_caps.h>
#include "CatalogCsv.h"
#include "SatelliteGeometry.h"
#include "CatalogSweep.h"
#include "TrackerConfig.h"
#include "CelestrakCA.h"
#include "astronomy.h"

struct SatelliteMarker {
    double utc=0; // Epoch at which this position was calculated, not publication time.
    float east,north,up; // Unit local ENU vector; projection does not wrap azimuth.
    float rangeKm,ageDays;
    uint32_t id;
    char name[24];
    bool shadow;
};
struct SatelliteSnapshot {
    SatelliteMarker* markers=nullptr; // Fixed PSRAM allocation; copy records under skyMutex.
    unsigned count=0,catalogCount=0,scanAt=0,staleCount=0;
    unsigned passes=0;
    double utc=0;
    char status[40]="NO ORBIT DATA";
};
extern SemaphoreHandle_t skyMutex;
extern volatile bool clockReady;
extern bool wifiRunning;
extern SatelliteSnapshot publishedSatellites;

extern volatile bool importRequested,retryRequested;

inline double preciseUtc() {timeval tv;gettimeofday(&tv,nullptr);return double(tv.tv_sec)+tv.tv_usec*1e-6;}
class BoundedFile:public Stream {
    File& file;size_t remaining;
public:
    BoundedFile(File& f,size_t limit):file(f),remaining(limit){}
    size_t write(uint8_t c)override{return write(&c,1);}
    size_t write(const uint8_t* data,size_t n)override {
        if(n>remaining)return 0;size_t done=file.write(data,n);remaining-=done;return done;
    }
    int available()override{return 0;}int read()override{return -1;}int peek()override{return -1;}
    void flush()override{file.flush();}
};

class SatelliteService {
    OrbitElements* catalog=nullptr;
    SatelliteMarker* positions=nullptr;
    unsigned count=0,known=0,stale=0;
    CatalogSweep sweep;
    void* scratch=nullptr;
    Preferences prefs;
    char status[40]="NO ORBIT DATA";
    bool storage=false,preferencesReady=false;
    uint32_t lastPublish=0,lastNetCheck=0;
    satgeo::Vector sun{1,0,0};
    double sunTime=0;

    bool loadFile(const char* path) {
        File file=LittleFS.open(path,"r");if(!file)return false;
        auto* next=(OrbitElements*)heap_caps_calloc(MAX_CATALOG_SATELLITES,sizeof(OrbitElements),MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT);
        if(!next){file.close();strcpy(status,"CATALOG MEMORY FULL");return false;}
        char line[512];CatalogCsv parser;unsigned rows=0;bool ok=true,header=false;
        while(file.available()) {
            size_t n=file.readBytesUntil('\n',line,sizeof(line)-1);line[n]=0;
            if(n==sizeof(line)-1){ok=false;break;}
            if(!n || !strcmp(line,"\r"))continue;
            if(!header){ok=parser.header(line);header=true;}
            else {
                if(rows==MAX_CATALOG_SATELLITES || !parser.row(line,next[rows])) {ok=false;break;}
                rows++;
            }
            if(!ok)break;
            if(rows%32==0)vTaskDelay(1);
        }
        file.close();
        if(!ok || !rows){free(next);return false;}
        free(catalog);catalog=next;count=rows;known=0;stale=0;sweep.reset(count);
        xSemaphoreTake(skyMutex,portMAX_DELAY);
        memset(positions,0,MAX_CATALOG_SATELLITES*sizeof(SatelliteMarker));
        publishedSatellites={};publishedSatellites.markers=positions;
        publishedSatellites.catalogCount=count;
        xSemaphoreGive(skyMutex);
        Serial.printf("Loaded %u Starlink orbits\n",count);return true;
    }
    void network() {
        if(!storage || !preferencesReady || !clockReady || WiFi.status()!=WL_CONNECTED)return;
        uint64_t now=(uint64_t)time(nullptr),attempt=prefs.getULong64("attempt",0);
        if(prefs.getBool("blocked",false) || (attempt && (now<attempt || now-attempt<ORBIT_REFRESH_SECONDS))) return;
        if(prefs.putULong64("attempt",now)!=sizeof(now)) {
            preferencesReady=false;strcpy(status,"UPDATE TIMER SAVE FAILED");return;
        }
        strcpy(status,"UPDATING ORBITS");publishStatus();
        NetworkClientSecure client;client.setCACert(CELESTRAK_CA);
        HTTPClient http;http.setConnectTimeout(15000);http.setTimeout(15000);
        http.setReuse(false);http.useHTTP10(true);
        http.setFollowRedirects(HTTPC_DISABLE_FOLLOW_REDIRECTS);
        if(!http.begin(client,"https://celestrak.org/NORAD/elements/gp.php?GROUP=starlink&FORMAT=csv")) {
            strcpy(status,"HTTPS INIT FAILED");prefs.putBool("blocked",true);return;
        }
        http.setUserAgent("ESP32-StarlinkTracker/1.0");
        int code=http.GET();
        if(code!=HTTP_CODE_OK) {
            snprintf(status,sizeof(status),"HTTP %d - USE CACHE",code);
            Serial.printf("Orbit download stopped: %s. No automatic retries; command R after investigating.\n",status);
            prefs.putBool("blocked",true);http.end();return;
        }
        int expected=http.getSize();constexpr size_t LIMIT=6*1024*1024;
        if(expected>(int)LIMIT){strcpy(status,"DOWNLOAD TOO LARGE");prefs.putBool("blocked",true);http.end();return;}
        File file=LittleFS.open("/incoming.csv","w");
        if(!file){strcpy(status,"CACHE WRITE FAILED");http.end();return;}
        BoundedFile sink(file,LIMIT);int written=http.writeToStream(&sink);
        file.flush();file.close();http.end();
        if(written<=0 || (expected>=0 && written!=expected) || !loadFile("/incoming.csv")) {
            strcpy(status,"INVALID DOWNLOAD - CACHE");LittleFS.remove("/incoming.csv");prefs.putBool("blocked",true);return;
        }
        LittleFS.remove("/backup.csv");
        if(LittleFS.exists("/catalog.csv") && !LittleFS.rename("/catalog.csv","/backup.csv")) {
            strcpy(status,"LIVE DATA - CACHE ERROR");return;
        }
        if(!LittleFS.rename("/incoming.csv","/catalog.csv")) {strcpy(status,"LIVE DATA - CACHE ERROR");return;}
        prefs.putULong64("download",now);strcpy(status,"ORBIT CACHE UPDATED");
    }
    void publishStatus() {
        xSemaphoreTake(skyMutex,portMAX_DELAY);
        strncpy(publishedSatellites.status,status,sizeof(publishedSatellites.status));
        publishedSatellites.catalogCount=count;
        xSemaphoreGive(skyMutex);
    }
    void updateSun(double now) {
        if(fabs(now-sunTime)<60)return;
        astro_time_t t=Astronomy_TimeFromDays((now-946728000.0)/86400.0);
        auto s=Astronomy_GeoVector(BODY_SUN,t,NO_ABERRATION);
        auto r=Astronomy_RotateVector(Astronomy_Rotation_EQJ_EQD(&t),s);
        if(r.status==ASTRO_SUCCESS) {sun={r.x,r.y,r.z};sun=sun*(1/sun.norm());sunTime=now;}
        // EQD approximates TEME for this coarse cylindrical eclipse indicator.
    }
    bool position(void* state,double now,satgeo::Vector& enu,satgeo::Vector& teme) {
        double r[3],v[3];if(!orbitPropagate(state,now,r,v))return false;
        teme={r[0],r[1],r[2]};
        enu=satgeo::topocentric(satgeo::temeToEarth(teme,now),OBSERVER_LATITUDE,OBSERVER_LONGITUDE,OBSERVER_HEIGHT_METRES);
        return enu.norm()>1;
    }
    void publish() {
        xSemaphoreTake(skyMutex,portMAX_DELAY);
        publishedSatellites.count=known;
        publishedSatellites.catalogCount=count;
        publishedSatellites.scanAt=sweep.cursor;
        publishedSatellites.staleCount=stale;
        publishedSatellites.passes=sweep.passes;
        publishedSatellites.utc=sweep.epoch;
        strcpy(publishedSatellites.status,status);
        xSemaphoreGive(skyMutex);
    }
public:
    void begin() {
        // This new project's dedicated filesystem partition contains only its orbit cache.
        storage=LittleFS.begin(true);preferencesReady=prefs.begin("starlink17b",false);
        positions=(SatelliteMarker*)heap_caps_calloc(MAX_CATALOG_SATELLITES,sizeof(SatelliteMarker),MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT);
        xSemaphoreTake(skyMutex,portMAX_DELAY);publishedSatellites.markers=positions;xSemaphoreGive(skyMutex);
        scratch=malloc(orbitStateSize());
        if(!positions || !scratch){strcpy(status,"PROPAGATOR MEMORY FULL");publishStatus();return;}
        if(storage && (loadFile("/catalog.csv") || loadFile("/backup.csv")))strcpy(status,"USING CACHED ORBITS");
        else strcpy(status,storage?"NEED WIFI OR CATALOG":"FILESYSTEM FAILED");
        if(prefs.getBool("blocked",false))strcpy(status,"DOWNLOAD BLOCKED - SEND R");
        if(!preferencesReady)strcpy(status,"UPDATE TIMER UNAVAILABLE");
        publishStatus();
    }
    void allowDownload() {prefs.putBool("blocked",false);strcpy(status,"RETRY AFTER 2H LIMIT");}
    void tick() {
        if(!positions || !scratch)return;
        if(retryRequested){retryRequested=false;allowDownload();}
        if(importRequested) {
            importRequested=false;
            if(storage && loadFile("/upload.csv")) {
                LittleFS.remove("/backup.csv");
                bool saved=!LittleFS.exists("/catalog.csv") || LittleFS.rename("/catalog.csv","/backup.csv");
                saved=saved && LittleFS.rename("/upload.csv","/catalog.csv");
                strcpy(status,saved?"IMPORTED ORBITS":"LIVE DATA - CACHE ERROR");
                Serial.println(saved?"CATALOG OK":"CATALOG ERROR: cache write");
            } else Serial.println("CATALOG ERROR: invalid CSV or capacity");
            publishStatus();
        }
        if((!count || sweep.passes>0) && !sweep.running && millis()-lastNetCheck>2000) {
            lastNetCheck=millis();network();publishStatus();
            // Keep Wi-Fi available for future two-hour refreshes. Offline cache works without it.
        }
        if(!clockReady || !count){vTaskDelay(pdMS_TO_TICKS(50));return;}
        double now=preciseUtc();
        if(!sweep.ready(now,POSITION_REFRESH_PAUSE_SECONDS)){vTaskDelay(pdMS_TO_TICKS(20));return;}
        if(!sweep.running) {
            sweep.start(now);stale=0;updateSun(now);
            Serial.printf("Catalogue pass %u starting: %u objects\n",sweep.passes+1,count);
        }
        uint32_t began=millis();
        do {
            int index=sweep.next();
            if(index<0)break;
            const OrbitElements& e=catalog[index];
            SatelliteMarker marker{};
            double age=fabs(sweep.epoch-e.epoch)/86400;
            if(age>MAX_ORBIT_AGE_DAYS)stale++;
            else if(orbitInit(&e,scratch)) {
                satgeo::Vector enu,teme;
                if(position(scratch,sweep.epoch,enu,teme)) {
                    double range=enu.norm();enu=enu*(1/range);
                    marker.utc=sweep.epoch;marker.east=enu.x;marker.north=enu.y;marker.up=enu.z;
                    marker.rangeKm=range;marker.ageDays=age;marker.id=e.id;
                    strcpy(marker.name,e.name);marker.shadow=satgeo::inShadow(teme,sun);
                }
            }
            // Publish each first result immediately, without another propagation.
            xSemaphoreTake(skyMutex,portMAX_DELAY);
            if(positions[index].utc>0)known--;
            positions[index]=marker;
            if(marker.utc>0)known++;
            xSemaphoreGive(skyMutex);
        } while(sweep.cursor<count && millis()-began<CATALOG_WORK_BUDGET_MS);
        if(sweep.cursor==count) {
            double finished=preciseUtc();
            Serial.printf("Catalogue pass %u complete: %u positions in %.2f seconds\n",sweep.passes+1,known,finished-sweep.epoch);
            sweep.finish(finished);publish();
        } else if(millis()-lastPublish>=200) {lastPublish=millis();publish();}
    }
};

