#include <Arduino.h>
#include <Wire.h>
#include <esp_heap_caps.h>
#include <esp_lcd_panel_io.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#include "Display_SPD2010.h"
#include "I2C_Driver.h"
#include "TCA9554PWR.h"
#include "Pointing.h"
#include "TrackerConfig.h"
#include "SkyPositions.h"
#include "TinyFont.h"
#include "wifi_secrets.h"
#include <WiFi.h>
#include <esp_sntp.h>
#include <sys/time.h>

// Manually aligned sky finder. Gyro heading is relative and drifts.
constexpr int SIZE=412, CENTER=206, LEVEL_BUTTON_PIN=0;
constexpr int POWER_BUTTON_PIN=6, BATTERY_ENABLE_PIN=7;
constexpr float VIEW_RADIUS=194, FOCAL=194.0f/tanf(FIELD_OF_VIEW_DEGREES*DEG_TO_RAD/2);
constexpr uint16_t SKY=0x0043, EARTH=0x01c3, WHITE=0xffff, YELLOW=0xffc0;
uint16_t *pixels;
SemaphoreHandle_t displayDone;
uint8_t imuAddress;
Vec3 bias{0,0,0}, latestAccel{0,0,1};
Pointing pointing;
ScreenFrame screen;
uint32_t lastSample, lastGood, lastFrame;
bool fault=false;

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
  if(xSemaphoreTake(displayDone,pdMS_TO_TICKS(1000))!=pdTRUE) {
    Serial.println("LCD transfer timeout; reset required.");
    while(true) delay(1000);
  }
}
void statusScreen(uint16_t color) {
  for(int i=0;i<SIZE*SIZE;i++) pixels[i]=0;
  line(160,160,252,252,color,6); line(252,160,160,252,color,6);
  present();
}

SemaphoreHandle_t skyMutex;
SkyPositions publishedSky;
bool skyAvailable=false;
time_t skyEpoch=0;
volatile bool clockReady=false;
bool calibrated=false, imuPresent=false, workerReady=false;
uint32_t alignedAt=0, wifiStarted=0;
bool wifiRunning=false;
const char* notice="POINT NORTH - PRESS BOOT";
uint32_t noticeUntil=0;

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

// Slow astronomical calculations do not block gyro sampling/rendering.
// Only this task calls Astronomy Engine (its internal caches are not reentrant).
void skyTask(void*) {
  SkyPositions computed;
  time_t previous=0;
  for(;;) {
    time_t now=time(nullptr);
    if(clockReady && (previous==0 || llabs((long long)now-previous)>=5)) {
      bool ok=computed.update(now,OBSERVER_LATITUDE,OBSERVER_LONGITUDE,OBSERVER_HEIGHT_METRES);
      xSemaphoreTake(skyMutex,portMAX_DELAY);
      publishedSky=computed; skyAvailable=ok; skyEpoch=now;
      xSemaphoreGive(skyMutex);
      previous=now;
    }
    vTaskDelay(pdMS_TO_TICKS(200));
  }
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
  if(wifiRunning && (clockReady || millis()-wifiStarted>30000)) {
    Serial.println(clockReady?"TIME OK: clock synchronized":"Wi-Fi time unavailable. Run set-time.ps1 over USB.");
    WiFi.disconnect(true); WiFi.mode(WIFI_OFF); wifiRunning=false;
  }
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
  static char buffer[48]; static size_t used=0; static bool overflow=false;
  while(Serial.available()) {
    char c=Serial.read();
    if(c=='\r') continue;
    if(c!='\n') {
      if(used<sizeof(buffer)-1) buffer[used++]=c; else overflow=true;
      continue;
    }
    buffer[used]=0;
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
  // Dot every viewing ray with the measured vertical. This horizon stays valid
  // at the zenith and when rolled; it uses the same projection as the planets.
  float base=FOCAL*screen.forward.dot(pointing.up);
  float slopeX=screen.right.dot(pointing.up),slopeY=-screen.up.dot(pointing.up);
  for(int y=0;y<SIZE;y++) for(int x=0;x<SIZE;x++) {
    int dx=x-CENTER,dy=y-CENTER;
    float altitude=base+dx*slopeX+dy*slopeY;
    pixels[y*SIZE+x]=(dx*dx+dy*dy>194*194)?0:(altitude>=0?SKY:EARTH);
  }
  SkyPositions snapshot; time_t epoch; bool valid;
  xSemaphoreTake(skyMutex,portMAX_DELAY);
  snapshot=publishedSky; epoch=skyEpoch; valid=skyAvailable;
  xSemaphoreGive(skyMutex);
  bool fresh=clockReady && valid && llabs((long long)time(nullptr)-epoch)<15;
  if(fresh && pointing.aligned && !fault) {
    static const uint16_t colors[]={0xffe0,0xffff,0xbdf7,0xffb4,0xfaa0,0xfed4,0xeeac,0x7fff,0x54ff};
    int labelX[9],labelY[9],labelWidth[9],labels=0;
    for(int i=0;i<9;i++) {
      const auto& body=snapshot.bodies[i];
      if(!body.valid || (!SHOW_BELOW_HORIZON && body.altitude<0)) continue;
      Vec3 v=pointing.direction(body.azimuth,body.altitude);
      float x,y;
      if(!projectDirection(v,screen.forward,screen.right,screen.up,FOCAL,VIEW_RADIUS-12,x,y)) continue;
      int px=CENTER+lroundf(x),py=CENTER+lroundf(y),r=i<2?7:4;
      disk(px,py,r,colors[i]);
      if(i==6) line(px-9,py+3,px+9,py-3,colors[i],1);
      int width=strlen(body.name)*12;
      for(int attempt=0;attempt<6;attempt++) {
        int ly=py+12+attempt*17;
        if(ly>330) ly=py-25-(attempt*17);
        if(ly<65 || ly>330) continue;
        int dy=abs(ly+7-CENTER)+8;
        if(dy>=180) continue;
        int half=int(sqrtf(180*180-dy*dy));
        if(width>2*half) continue;
        int lx=constrain(px-width/2,CENTER-half,CENTER+half-width);
        bool collision=false;
        for(int j=0;j<labels;j++)
          if(lx<labelX[j]+labelWidth[j]+3 && lx+width+3>labelX[j] &&
             ly<labelY[j]+17 && ly+17>labelY[j]) collision=true;
        if(collision) continue;
        textAt(lx,ly,body.name,colors[i]);
        labelX[labels]=lx;labelY[labels]=ly;labelWidth[labels++]=width;
        break;
      }
    }
  }
  line(198,206,202,206,WHITE,1); line(210,206,214,206,WHITE,1);
  line(206,198,206,202,WHITE,1); line(206,210,206,214,WHITE,1);
  char heading[40];
  if(pointing.aligned && !fault) {
    float az=atan2f(screen.forward.dot(pointing.east),screen.forward.dot(pointing.north))*RAD_TO_DEG;
    if(az<0) az+=360;
    float alt=asinf(constrain(screen.forward.dot(pointing.up),-1.0f,1.0f))*RAD_TO_DEG;
    snprintf(heading,sizeof(heading),"AZ %03d  ALT %d",int(az)%360,int(lroundf(alt)));
    centered(47,heading);
  } else centered(47,"SKY TRACKER");
  if(fault) {
    centered(170,"SENSOR FAULT",0xf800);
    centered(194,"HOLD BOOT TO RETRY");
  } else if(!pointing.aligned) {
    centered(160,"POINT TRUE NORTH",YELLOW);
    centered(184,"PRESS BOOT",YELLOW);
  }
  if(!clockReady) centered(300,wifiRunning?"GETTING WIFI TIME":"SET TIME VIA USB",YELLOW);
  else if(!workerReady || !fresh) centered(300,"WAITING FOR SKY DATA",YELLOW);
  else {
    tm utc{}; time_t now=time(nullptr);gmtime_r(&now,&utc);
    char stamp[24]; snprintf(stamp,sizeof(stamp),"UTC %02d:%02d:%02d",utc.tm_hour,utc.tm_min,utc.tm_sec);
    centered(345,stamp,0x9cf3);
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
  pixels=static_cast<uint16_t*>(heap_caps_malloc(SIZE*SIZE*2,MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT));
  if(!pixels) {Serial.println("PSRAM allocation failed");while(true) delay(1000);}
  workerReady=xTaskCreate(skyTask,"ephemeris",16384,nullptr,1,nullptr)==pdPASS;
  startWifi();
  imuPresent=initIMU(); fault=!imuPresent;
  if(imuPresent) calibrate();
  Serial.println("Commands (newline): N = north, C = calibrate, T <Unix seconds> = UTC.");
}

void loop() {
  serialCommands(); pollWifi();
  static bool pressed=false; static uint32_t pressTime=0;
  bool button=digitalRead(LEVEL_BUTTON_PIN)==LOW;
  if(button && !pressed) pressTime=millis();
  if(!button && pressed) {
    uint32_t duration=millis()-pressTime;
    if(duration>=1200) {imuPresent=initIMU();fault=!imuPresent;if(imuPresent)calibrate();}
    else if(duration>30) alignNorth();
  }
  pressed=button;
  if(calibrated && !fault) {
    Vec3 a,g;
    if(sample(a,g)) {
      uint32_t now=micros(); float dt=(now-lastSample)*1e-6f;lastSample=now;
      if(dt>0.25f) {fault=true;pointing.aligned=false;Serial.println("IMU gap; hold BOOT to recalibrate.");}
      else {pointing.update(a,(g-bias)*DEG_TO_RAD,dt);latestAccel=a;lastGood=millis();}
    }
    if(millis()-lastGood>250) {fault=true;pointing.aligned=false;}
  }
  if(millis()-lastFrame>=50) {lastFrame=millis();render();}
  delay(1);
}


