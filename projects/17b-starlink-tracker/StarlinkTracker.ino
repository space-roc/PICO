#include <Arduino.h>
#include <Wire.h>
#include <esp_heap_caps.h>
#include <esp_lcd_panel_io.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#include "Display_SPD2010.h"
#include "Touch_SPD2010.h"
#include "I2C_Driver.h"
#include "TCA9554PWR.h"
#include "Pointing.h"
#include "TrackerConfig.h"
#include "SatelliteService.h"
#include "TinyFont.h"
#include "SatelliteColours.h"
#include "wifi_secrets.h"
#include <WiFi.h>
#include <esp_sntp.h>
#include <sys/time.h>

// Manually aligned sky finder. Gyro heading is relative and drifts.
constexpr int SIZE=412, CENTER=206, LEVEL_BUTTON_PIN=0;
constexpr int POWER_BUTTON_PIN=6, BATTERY_ENABLE_PIN=7;
constexpr float VIEW_RADIUS=194;
unsigned fovIndex=INITIAL_FOV_INDEX;
float viewScale=projectionScale(FIELD_OF_VIEW_OPTIONS[INITIAL_FOV_INDEX],VIEW_RADIUS);
constexpr uint16_t SKY=0x0043, EARTH=0x01c3, WHITE=0xffff, YELLOW=0xffc0;
uint16_t *pixels;
SemaphoreHandle_t displayDone;
uint8_t imuAddress;
Vec3 bias{0,0,0}, latestAccel{0,0,1};
Pointing pointing;
ScreenFrame screen;
uint32_t lastSample, lastGood, lastFrame;
bool fault=false;
void serviceIMU();

// Separate task keeps PWR usable even during calibration or a sensor fault.
void powerButtonTask(void*) {
  bool armed=false, holding=false;
  uint32_t started=0;
  for(;;) {
    bool pressed=digitalRead(POWER_BUTTON_PIN)==LOW;
    if(!pressed) {armed=true;holding=false;}
    if(armed && pressed) {
      if(!holding) {holding=true;started=millis();}
      if(millis()-started>=2000) {
        digitalWrite(BATTERY_ENABLE_PIN,LOW);
        // USB can still supply power. Hold battery power off until reset.
        vTaskDelete(nullptr);
      }
    }
    vTaskDelay(pdMS_TO_TICKS(20));
  }
}

// Build helper wires this into the vendor driver. Never reuse a DMA buffer early.
bool attitudeDisplayDone(esp_lcd_panel_io_handle_t, esp_lcd_panel_io_event_data_t*, void*) {
  BaseType_t wake=pdFALSE;
  xSemaphoreGiveFromISR(displayDone,&wake);
  return wake==pdTRUE;
}
bool readRegs(uint8_t reg,uint8_t *data,size_t count) {
  Wire.beginTransmission(imuAddress); Wire.write(reg);
  if(Wire.endTransmission(false)!=0) return false;
  if(Wire.requestFrom(imuAddress,count)!=count) return false;
  for(size_t i=0;i<count;i++) data[i]=Wire.read();
  return true;
}
bool writeReg(uint8_t reg,uint8_t value) {
  Wire.beginTransmission(imuAddress); Wire.write(reg); Wire.write(value);
  return Wire.endTransmission()==0;
}
bool initIMU() {
  uint8_t id=0;
  for(uint8_t address : {uint8_t(0x6b),uint8_t(0x6a)}) {
    imuAddress=address;
    if(readRegs(0,&id,1) && id==0x05) {
      // Auto-increment; disable while configuring; +/-4g, +/-512deg/s, 250Hz.
      if(!writeReg(8,0) || !writeReg(2,0x40) || !writeReg(3,0x15) ||
         !writeReg(4,0x55) || !writeReg(6,0x11) || !writeReg(7,0) ||
         !writeReg(8,0x43)) return false;
      delay(100); return true;
    }
  }
  return false;
}
bool sample(Vec3 &a,Vec3 &g) {
  uint8_t status, bytes[12];
  if(!readRegs(0x2e,&status,1) || (status&3)!=3 || !readRegs(0x35,bytes,12)) return false;
  float v[6];
  for(int i=0;i<6;i++) v[i]=int16_t(uint16_t(bytes[2*i]) | uint16_t(bytes[2*i+1])<<8);
  a={v[0]/8192,v[1]/8192,v[2]/8192};
  g={v[3]/64,v[4]/64,v[5]/64};
  return true;
}
void pixel(int x,int y,uint16_t color) {
  if(x>=0 && y>=0 && x<SIZE && y<SIZE) pixels[y*SIZE+x]=color;
}
void line(int x0,int y0,int x1,int y1,uint16_t color,int width=2) {
  int dx=abs(x1-x0),sx=x0<x1?1:-1,dy=-abs(y1-y0),sy=y0<y1?1:-1,err=dx+dy;
  for(;;) {
    for(int j=0;j<width;j++) for(int i=0;i<width;i++) pixel(x0+i,y0+j,color);
    if(x0==x1 && y0==y1) break;
    int e=err*2; if(e>=dy){err+=dy;x0+=sx;} if(e<=dx){err+=dx;y0+=sy;}
  }
}
void present() {
  LCD_addWindow(0,0,SIZE-1,SIZE-1,pixels);
  uint32_t started=millis();
  while(xSemaphoreTake(displayDone,pdMS_TO_TICKS(2))!=pdTRUE) {
    serviceIMU();
    if(millis()-started>=1000) {
      Serial.println("LCD transfer timeout; reset required.");
      while(true) delay(1000);
    }
  }
}
void statusScreen(uint16_t color) {
  for(int i=0;i<SIZE*SIZE;i++) pixels[i]=0;
  line(160,160,252,252,color,6); line(252,160,160,252,color,6);
  present();
}

SemaphoreHandle_t skyMutex;
SatelliteSnapshot publishedSatellites;

volatile bool importRequested=false,retryRequested=false;
volatile bool clockReady=false;
bool calibrated=false, imuPresent=false, workerReady=false;
uint32_t alignedAt=0, wifiStarted=0;
bool wifiRunning=false;
const char* notice="POINT NORTH - PRESS BOOT";
uint32_t noticeUntil=0;

// Cooperative sampling also runs inside expensive drawing and DMA waits.
// All Wire transactions remain on one task, including touch and calibration.
void serviceIMU() {
  static uint32_t checked=0;
  uint32_t now=micros();
  if(!calibrated || fault || uint32_t(now-checked)<4000)return;
  checked=now;
  Vec3 a,g;
  if(sample(a,g)) {
    now=micros();float dt=uint32_t(now-lastSample)*1e-6f;
    lastSample=now;lastGood=millis();latestAccel=a;
    if(dt>0.25f) {
      // Missing gyro history invalidates heading, but is not a dead sensor.
      // Do not extrapolate the latest sample across an unobserved interval.
      pointing.aligned=false;
      notice="TIMING GAP - ALIGN NORTH";noticeUntil=millis()+5000;
      Serial.printf("IMU scheduling gap %.1f ms; point north and press BOOT.\n",dt*1000);
    } else pointing.update(a,(g-bias)*DEG_TO_RAD,dt);
  } else if(millis()-lastGood>250) {
    fault=true;pointing.aligned=false;
    Serial.println("IMU read timeout: no fresh sensor data for 250 ms; hold BOOT to retry.");
  }
}

void textAt(int x,int y,const char* value,uint16_t color,int scale=2) {
  while(*value) {
    const uint8_t* g=glyph(*value++);
    for(int col=0;col<5;col++) for(int row=0;row<7;row++) if(g[col]&(1<<row))
      for(int yy=0;yy<scale;yy++) for(int xx=0;xx<scale;xx++)
        pixel(x+col*scale+xx,y+row*scale+yy,color);
    x+=6*scale;
  }
}
void centered(int y,const char* value,uint16_t color=WHITE,int scale=2) {
  textAt(CENTER-int(strlen(value))*3*scale,y,value,color,scale);
}
void message(const char* first,const char* second) {
  for(int i=0;i<SIZE*SIZE;i++) pixels[i]=SKY;
  centered(176,first,YELLOW); centered(212,second); present();
}
void disk(int x,int y,int radius,uint16_t color) {
  for(int dy=-radius;dy<=radius;dy++) for(int dx=-radius;dx<=radius;dx++)
    if(dx*dx+dy*dy<=radius*radius) pixel(x+dx,y+dy,color);
}

void skyTask(void*) {
  SatelliteService service;
  service.begin();
  for(;;) {service.tick();vTaskDelay(1);}
}
void timeReceived(struct timeval*) { clockReady=true; }
void startWifi() {
  if(strlen(WIFI_SSID)==0) return;
  WiFi.mode(WIFI_STA);
  WiFi.begin(WIFI_SSID,WIFI_PASSWORD);
  sntp_set_time_sync_notification_cb(timeReceived);
  configTime(0,0,"pool.ntp.org","time.google.com");
  wifiStarted=millis(); wifiRunning=true;
}
void pollWifi() {
  // Satellite data refresh needs Wi-Fi beyond the initial clock synchronization.
  wifiRunning=WiFi.status()==WL_CONNECTED;
}
bool calibrate() {
  pointing.aligned=false; calibrated=false;
  message("HOLD UPRIGHT LEVEL","KEEP STILL");
  Vec3 sum{0,0,0},accSum{0,0,0},first{0,0,0}; int count=0;
  uint32_t start=millis();
  while(count<400 && millis()-start<10000) {
    Vec3 a,g;
    if(sample(a,g)) {
      if(count==0) first=a;
      if(g.norm()>8 || fabsf(a.norm()-1)>0.15f || (a-first).norm()>0.08f) {
        count=0; sum={0,0,0}; accSum={0,0,0};
      } else {sum=sum+g;accSum=accSum+a;count++;}
    }
    delay(5);
  }
  if(count<400) {fault=true;return false;}
  bias=sum*(1.0f/count); latestAccel=accSum*(1.0f/count);
  if(!screen.calibrate(latestAccel,SCREEN_FORWARD)) {
    Serial.println("Calibration needs upright display, back aimed horizontally. Hold BOOT to retry.");
    fault=true; return false;
  }
  Serial.printf("Screen up: %.3f %.3f %.3f; forward: %.0f %.0f %.0f\n",
    screen.up.x,screen.up.y,screen.up.z,screen.forward.x,screen.forward.y,screen.forward.z);
  pointing.up=latestAccel.unit();
  // Seed a valid orthogonal frame for the horizon, but do not claim north yet.
  Vec3 seed=fabsf(pointing.up.x)<0.8f ? Vec3{1,0,0} : Vec3{0,1,0};
  pointing.east=(seed-pointing.up*seed.dot(pointing.up)).unit();
  pointing.north=pointing.up.cross(pointing.east).unit();
  lastSample=micros(); lastGood=millis(); calibrated=true; fault=false;
  Serial.println("Gyro calibrated. Point back of display toward TRUE north; press BOOT.");
  return true;
}
void alignNorth() {
  if(!calibrated || fault) return;
  if(pointing.alignNorth(latestAccel,screen.forward)) {
    alignedAt=millis(); notice="NORTH ALIGNED"; noticeUntil=millis()+2500;
    Serial.println("North aligned manually; gyro heading will drift.");
  } else {
    notice="HOLD SCREEN UPRIGHT"; noticeUntil=millis()+3000;
  }
}

void serialCommands() {
  static char buffer[768]; static File uploadFile; static size_t uploadBytes=0; static size_t used=0; static bool overflow=false;
  while(Serial.available()) {
    char c=Serial.read();
    if(c=='\r') continue;
    if(c!='\n') {
      if(used<sizeof(buffer)-1) buffer[used++]=c; else overflow=true;
      continue;
    }
    buffer[used]=0;
    if(!overflow && !strcmp(buffer,"BEGINCAT")) {
      if(uploadFile)uploadFile.close();
      uploadFile=LittleFS.open("/upload.csv","w");uploadBytes=0;
      Serial.println(uploadFile?"CAT BEGIN":"CAT ERROR");used=0;continue;
    }
    if(!overflow && !strncmp(buffer,"D ",2)) {
      size_t bytes=strlen(buffer+2);
      if(!uploadFile || uploadBytes+bytes+2>6*1024*1024 || uploadFile.println(buffer+2)!=bytes+2) {
        if(uploadFile)uploadFile.close();Serial.println("CAT ERROR");
      } else {uploadBytes+=bytes+2;Serial.println("CAT LINE");}
      used=0;continue;
    }
    if(!overflow && !strcmp(buffer,"ENDCAT")) {
      if(uploadFile){uploadFile.flush();uploadFile.close();importRequested=true;}
      else Serial.println("CAT ERROR");
      used=0;continue;
    }
    if(!overflow && !strcmp(buffer,"R")) {retryRequested=true;used=0;continue;}
    if(!overflow && buffer[0]=='T' && buffer[1]==' ') {
      char* end=nullptr; long long epoch=strtoll(buffer+2,&end,10);
      if(end!=buffer+2 && *end==0 && epoch>=1577836800LL && epoch<4102444800LL) {
        timeval tv{}; tv.tv_sec=epoch;
        if(settimeofday(&tv,nullptr)==0) {clockReady=true;Serial.println("TIME OK: USB UTC set");}
      } else Serial.println("Invalid UTC: use T followed by Unix seconds (2020-2099).");
    } else if(!overflow && strcmp(buffer,"N")==0) alignNorth();
    else if(!overflow && strcmp(buffer,"C")==0) {
      imuPresent=initIMU(); if(imuPresent) calibrate();
    }
    used=0; overflow=false;
  }
}

void render() {
  serviceIMU();
  const Pointing view=pointing; // Freeze this frame while live tracking continues.
  // Dot every viewing ray with the measured vertical. This horizon stays valid
  // at the zenith and when rolled; it uses the same projection as the planets.
  float base=screen.forward.dot(view.up);
  float slopeX=screen.right.dot(view.up),slopeY=-screen.up.dot(view.up);
  for(int y=0;y<SIZE;y++) {
    if((y&7)==0)serviceIMU();
    for(int x=0;x<SIZE;x++) {
    int dx=x-CENTER,dy=y-CENTER;
    float u=dx/viewScale,v=dy/viewScale;
    float altitude=(1-u*u-v*v)*base+2*u*slopeX+2*v*slopeY;
    pixels[y*SIZE+x]=(dx*dx+dy*dy>194*194)?0:(altitude>=0?SKY:EARTH);
    }
  }
  static SatelliteSnapshot snapshot;
  xSemaphoreTake(skyMutex,portMAX_DELAY);

  snapshot=publishedSatellites;
  xSemaphoreGive(skyMutex);
  double nowUtc=preciseUtc(),oldestPosition=nowUtc;
  bool fresh=clockReady && snapshot.markers && snapshot.count>0;
  int shown=0;float nearestDistance=1e9;bool hasNearest=false;
  SatelliteMarker nearest{};
  static SatelliteMarker chunk[64];
  if(fresh && pointing.aligned && !fault) {
    for(unsigned baseIndex=0;baseIndex<snapshot.catalogCount;baseIndex+=64) {
      serviceIMU();
      unsigned length=min(64U,snapshot.catalogCount-baseIndex);
      // Short locks prevent tearing while the worker fills the map progressively.
      xSemaphoreTake(skyMutex,portMAX_DELAY);
      memcpy(chunk,snapshot.markers+baseIndex,length*sizeof(SatelliteMarker));
      xSemaphoreGive(skyMutex);
      for(unsigned i=0;i<length;i++) {
        const auto& m=chunk[i];
        if(m.utc<=0 || fabs(nowUtc-m.utc)>MAX_POSITION_AGE_SECONDS ||
           (!SHOW_BELOW_HORIZON && m.up<0))continue;
        Vec3 v=view.east*m.east+view.north*m.north+view.up*m.up;
        float x,y;
        if(!projectDirection(v,screen.forward,screen.right,screen.up,viewScale,VIEW_RADIUS,x,y))continue;
        uint16_t color=satelliteColour(m.up,m.shadow,m.ageDays);
        disk(CENTER+lroundf(x),CENTER+lroundf(y),m.shadow?2:3,color);
        shown++;oldestPosition=fmin(oldestPosition,m.utc);
        float distance=x*x+y*y;
        if(distance<nearestDistance){nearest=m;hasNearest=true;nearestDistance=distance;}
      }
    }
    if(hasNearest) {
      centered(270,nearest.name,satelliteColour(nearest.up,nearest.shadow,nearest.ageDays));
      char detail[48];snprintf(detail,sizeof(detail),"%u KM  %s",(unsigned)nearest.rangeKm,nearest.ageDays>2?"OLD ORBIT":nearest.shadow?"SHADOW":"SUNLIT");
      centered(290,detail,YELLOW,1);
    }
  }
  char totals[48];snprintf(totals,sizeof(totals),"VIEW %d  MAP %u  ALL %u",shown,snapshot.count,snapshot.catalogCount);
  centered(320,totals,WHITE,1);
  char fovLabel[48];
  snprintf(fovLabel,sizeof(fovLabel),"FOV %g DEG  STARLINKS %d",double(FIELD_OF_VIEW_OPTIONS[fovIndex]),shown);
  centered(72,fovLabel,WHITE,1);
  if(snapshot.staleCount && snapshot.count==0) centered(337,"OLD ORBITS HIDDEN - REFRESH",YELLOW,1);
  else centered(337,snapshot.status,0x9cf3,1);
  line(198,206,202,206,WHITE,1); line(210,206,214,206,WHITE,1);
  line(206,198,206,202,WHITE,1); line(206,210,206,214,WHITE,1);
  char heading[40];
  if(pointing.aligned && !fault) {
    float az=atan2f(screen.forward.dot(view.east),screen.forward.dot(view.north))*RAD_TO_DEG;
    if(az<0) az+=360;
    float alt=asinf(constrain(screen.forward.dot(view.up),-1.0f,1.0f))*RAD_TO_DEG;
    snprintf(heading,sizeof(heading),"AZ %03d  ALT %d",int(az)%360,int(lroundf(alt)));
    centered(47,heading);
  } else centered(47,"STARLINK TRACKER");
  if(fault) {
    centered(170,"SENSOR FAULT",0xf800);
    centered(194,"HOLD BOOT TO RETRY");
  } else if(!pointing.aligned) {
    centered(160,"POINT TRUE NORTH",YELLOW);
    centered(184,"PRESS BOOT",YELLOW);
  }
  if(!clockReady) centered(300,wifiRunning?"GETTING WIFI TIME":"SET TIME VIA USB",YELLOW);
  else if(!workerReady || !snapshot.catalogCount) centered(300,"WAITING FOR ORBITS",YELLOW,1);
  else {
    char progress[48];
    snprintf(progress,sizeof(progress),"%s %u OF %u  AGE %uS",snapshot.passes?"SCAN":"FIRST",snapshot.scanAt,snapshot.catalogCount,shown?(unsigned)fmax(0,nowUtc-oldestPosition):0);
    centered(306,progress,YELLOW,1);
  }
  if(clockReady) {
    tm utc{}; time_t now=time(nullptr);gmtime_r(&now,&utc);
    char stamp[24]; snprintf(stamp,sizeof(stamp),"UTC %02d:%02d:%02d",utc.tm_hour,utc.tm_min,utc.tm_sec);
    centered(353,stamp,0x9cf3,1);
  }
  if((int32_t)(noticeUntil-millis())>0) centered(272,notice,YELLOW,1);
  centered(370,pointing.aligned && millis()-alignedAt>120000?"REALIGN NORTH":"MANUAL HEADING",YELLOW,1);
  present();
}

void setup() {
  pinMode(BATTERY_ENABLE_PIN,OUTPUT); digitalWrite(BATTERY_ENABLE_PIN,HIGH);
  pinMode(POWER_BUTTON_PIN,INPUT); pinMode(LEVEL_BUTTON_PIN,INPUT_PULLUP);
  Serial.begin(115200);
  xTaskCreate(powerButtonTask,"power-button",2048,nullptr,1,nullptr);
  displayDone=xSemaphoreCreateBinary(); skyMutex=xSemaphoreCreateMutex();
  if(!displayDone || !skyMutex) while(true) delay(1000);
  I2C_Init(); Wire.setTimeOut(50);
  TCA9554PWR_Init(0); Backlight_Init(); LCD_Init(); Set_Backlight(35);
  Touch_Init();
  pixels=static_cast<uint16_t*>(heap_caps_malloc(SIZE*SIZE*2,MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT));
  if(!pixels) {Serial.println("PSRAM allocation failed");while(true) delay(1000);}
  workerReady=xTaskCreate(skyTask,"satellites",24576,nullptr,1,nullptr)==pdPASS;
  startWifi();
  imuPresent=initIMU(); fault=!imuPresent;
  if(imuPresent) calibrate();
  Serial.println("Commands (newline): N = north, C = calibrate, T <Unix seconds> = UTC.");
}

// Main-task polling keeps touch and IMU access to Wire sequential.
// Debounced release prevents a held finger cycling repeatedly.
void pollTouch() {
  static uint32_t polled=0,lastContact=0;
  static bool held=false;
  uint32_t now=millis();
  if(now-polled<30)return;
  polled=now;
  uint16_t x=0,y=0,strength=0;uint8_t count=0;
  bool down=Touch_Get_xy(&x,&y,&strength,&count,1) && strength>0;
  if(down) {
    lastContact=now;
    if(!held) {
      held=true;
      fovIndex=(fovIndex+1)%(sizeof(FIELD_OF_VIEW_OPTIONS)/sizeof(FIELD_OF_VIEW_OPTIONS[0]));
      viewScale=projectionScale(FIELD_OF_VIEW_OPTIONS[fovIndex],VIEW_RADIUS);
      Serial.printf("FOV %g degrees\n",double(FIELD_OF_VIEW_OPTIONS[fovIndex]));
    }
  } else if(now-lastContact>=180) held=false;
}

void loop() {
  serviceIMU();
  serialCommands(); pollWifi();
  serviceIMU();pollTouch();serviceIMU();
  static bool pressed=false; static uint32_t pressTime=0;
  bool button=digitalRead(LEVEL_BUTTON_PIN)==LOW;
  if(button && !pressed) pressTime=millis();
  if(!button && pressed) {
    uint32_t duration=millis()-pressTime;
    if(duration>=1200) {imuPresent=initIMU();fault=!imuPresent;if(imuPresent)calibrate();}
    else if(duration>30) alignNorth();
  }
  pressed=button;
  if(millis()-lastFrame>=DISPLAY_FRAME_MS) {lastFrame=millis();render();}
  delay(1);
}




