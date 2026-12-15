#pragma once
#include <stdint.h>
#include <math.h>

constexpr uint16_t satelliteRgb(unsigned r,unsigned g,unsigned b) {
    return uint16_t(((r&248)<<8)|((g&252)<<3)|(b>>3));
}
constexpr uint16_t SAT_LIGHT_YELLOW=satelliteRgb(255,244,153);
constexpr uint16_t SAT_DIM_YELLOW=satelliteRgb(136,112,32);
constexpr uint16_t SAT_LIGHT_BLUE=satelliteRgb(130,205,255);
constexpr uint16_t SAT_DARK_BLUE=satelliteRgb(40,72,128);
constexpr uint16_t SAT_OLD_PURPLE=satelliteRgb(192,96,240);

inline uint16_t satelliteColour(float up,bool shadow,float ageDays) {
    if(ageDays>2.0f)return SAT_OLD_PURPLE;
    if(up<0)return shadow ? SAT_DARK_BLUE : SAT_DIM_YELLOW;
    // ENU up is sin(elevation); interpolate in elevation rather than sine.
    float t=asinf(fminf(up,1.0f))*0.6366197723675813f;
    return satelliteRgb(lroundf(96+159*t),lroundf(8+247*t),lroundf(24+231*t));
}
