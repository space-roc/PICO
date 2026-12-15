#include <Arduino.h>
#include <Wire.h>
#include <esp_heap_caps.h>
#include <esp_lcd_panel_io.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#include "Display_SPD2010.h"
#include "I2C_Driver.h"
#include "TCA9554PWR.h"
#include "AttitudeFilter.h"

// Educational desktop instrument, not aircraft navigation equipment.
constexpr int SIZE=412, CENTER=206, LEVEL_BUTTON_PIN=0;
constexpr int POWER_BUTTON_PIN=6, BATTERY_ENABLE_PIN=7;
constexpr float PITCH_SCALE=3.0f;
constexpr uint16_t SKY=0x2456, EARTH=0x9245, WHITE=0xffff, YELLOW=0xffc0;
uint16_t *pixels;
SemaphoreHandle_t displayDone;
uint8_t imuAddress;
Vec3 bias{0,0,0}, latestAccel{0,0,1};
AttitudeFilter attitude;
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
void render() {
  float roll=attitude.roll()*DEG_TO_RAD, pitch=attitude.pitch();
  float s=sinf(roll),c=cosf(roll),offset=pitch*PITCH_SCALE;
  for(int y=0;y<SIZE;y++) for(int x=0;x<SIZE;x++) {
    int dx=x-CENTER,dy=y-CENTER;
    float h=s*dx+c*dy-offset;
    pixels[y*SIZE+x]=(dx*dx+dy*dy>194*194)?0:(fabsf(h)<1.3f?WHITE:(h<0?SKY:EARTH));
  }
  // Pitch ladder rotates with the horizon. Each rung represents 10 degrees.
  for(int degrees=-30;degrees<=30;degrees+=10) {
    if(!degrees) continue;
    float v=offset-degrees*PITCH_SCALE;
    int half=(abs(degrees)==20)?32:22;
    line(CENTER-half*c+v*s,CENTER+half*s+v*c,
         CENTER+half*c+v*s,CENTER-half*s+v*c,WHITE);
  }
  for(int degrees : {-60,-45,-30,-20,-10,0,10,20,30,45,60}) {
    float a=degrees*DEG_TO_RAD; int inner=(degrees%30==0)?165:175;
    line(CENTER+sinf(a)*inner,CENTER-cosf(a)*inner,
         CENTER+sinf(a)*188,CENTER-cosf(a)*188,WHITE);
  }
  // Moving bank pointer and fixed aircraft wings.
  int bx=CENTER-s*155,by=CENTER-c*155;
  line(bx,by,bx-7,by+12,YELLOW,3); line(bx,by,bx+7,by+12,YELLOW,3);
  line(125,206,181,206,YELLOW,4); line(181,206,181,218,YELLOW,4);
  line(231,206,283,206,YELLOW,4); line(231,206,231,218,YELLOW,4);
  line(201,206,211,206,YELLOW,4);
  present();
}
bool calibrate() {
  statusScreen(YELLOW);
  Serial.println("Keep still in your intended level position for 2 seconds.");
  Vec3 sum{0,0,0},accSum{0,0,0},first{0,0,0}; int count=0;
  uint32_t start=millis();
  while(count<400 && millis()-start<8000) {
    Vec3 a,g;
    if(sample(a,g)) {
      if(count==0) first=a;
      if(g.norm()>8 || fabsf(a.norm()-1)>0.15f || (a-first).norm()>0.08f) {
        count=0; sum={0,0,0}; accSum={0,0,0};
      } else {sum=sum+g;accSum=accSum+a;count++;}
    }
    delay(5);
  }
  if(count<400) return false;
  bias=sum*(1.0f/count); latestAccel=accSum*(1.0f/count);
  attitude.cage(latestAccel); lastSample=micros(); lastGood=millis();
  Serial.println("Ready. BOOT: set level. Serial c: recalibrate gyro.");
  return true;
}
void setup() {
  // Assert immediately, before LCD initialization and gyro calibration.
  pinMode(BATTERY_ENABLE_PIN,OUTPUT);
  digitalWrite(BATTERY_ENABLE_PIN,HIGH);
  pinMode(POWER_BUTTON_PIN,INPUT);
  Serial.begin(115200); pinMode(LEVEL_BUTTON_PIN,INPUT_PULLUP);
  if(xTaskCreate(powerButtonTask,"power-button",2048,nullptr,1,nullptr)!=pdPASS)
    Serial.println("Power-button task failed; battery hold remains enabled.");
  displayDone=xSemaphoreCreateBinary();
  if(!displayDone) while(true) delay(1000);
  I2C_Init(); Wire.setTimeOut(50);
  TCA9554PWR_Init(0); Backlight_Init(); LCD_Init();
  pixels=static_cast<uint16_t*>(heap_caps_malloc(SIZE*SIZE*2,MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT));
  if(!pixels) {Serial.println("PSRAM allocation failed");while(true) delay(1000);}
  if(!initIMU()) {Serial.println("QMI8658 missing; reset to retry");statusScreen(0xf800);while(true) delay(1000);}
  fault=!calibrate();
  if(fault) {Serial.println("Calibration failed. Keep still and send c.");statusScreen(0xf800);}
}
void loop() {
  if(Serial.available() && Serial.read()=='c') {
    fault=!calibrate(); if(fault) statusScreen(0xf800);
  }
  static bool pressed=false;
  static uint32_t pressTime=0;
  bool button=digitalRead(LEVEL_BUTTON_PIN)==LOW;
  if(button && !pressed) pressTime=millis();
  if(!button && pressed && millis()-pressTime>30 && !fault) attitude.cage(latestAccel);
  pressed=button;
  if(fault) {delay(5);return;}
  Vec3 a,g;
  if(sample(a,g)) {
    uint32_t now=micros(); float dt=(now-lastSample)*1e-6f; lastSample=now;
    if(dt>0.2f) {fault=true;statusScreen(0xf800);Serial.println("IMU timing gap; send c to recover");return;}
    attitude.update(a,(g-bias)*DEG_TO_RAD,dt); latestAccel=a; lastGood=millis();
  }
  if(millis()-lastGood>200) {fault=true;statusScreen(0xf800);Serial.println("IMU data lost; send c to recover");return;}
  if(millis()-lastFrame>=40) {lastFrame=millis();render();}
  delay(1);
}

