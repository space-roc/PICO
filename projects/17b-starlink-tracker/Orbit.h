#pragma once
#include <stddef.h>
#include <stdint.h>

typedef struct {
    double epoch; // UTC Unix seconds, with fractional seconds preserved.
    double meanMotion, eccentricity, inclination, raan, argument, anomaly;
    double bstar, ndot, nddot;
    uint32_t id;
    char name[24];
} OrbitElements;

#ifdef __cplusplus
extern "C" {
#endif
size_t orbitStateSize(void);
int orbitInit(const OrbitElements* elements,void* state);
int orbitPropagate(void* state,double unixSeconds,double position[3],double velocity[3]);
#ifdef __cplusplus
}
#endif
