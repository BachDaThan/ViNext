/* Minimal freestanding <math.h> for ViNext wasm capsules (v9.1). */
#ifndef _VN_MATH_H
#define _VN_MATH_H
double fabs(double x);
float fabsf(float x);
double sqrt(double x);
float sqrtf(float x);
double floor(double x);
double ceil(double x);
double pow(double x, double y);
double powf(float x, float y);
double exp(double x);
double exp2(double x);
double log(double x);
double log2(double x);
double log10(double x);
double cos(double x);
double sin(double x);
double atan2(double y, double x);
#define HUGE_VAL (1.0e308 * 10.0)
#define isfinite(x) __builtin_isfinite(x)
#define isnan(x) __builtin_isnan(x)
#define isinf(x) __builtin_isinf(x)
#define NAN (__builtin_nanf(""))
#endif
