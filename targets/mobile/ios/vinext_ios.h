/* ViNext v3.1 — iOS/macOS/tvOS C-ABI Bridge Header (imported by SwiftPM CViNext) */
#ifndef VINEXT_IOS_H
#define VINEXT_IOS_H
#include <stddef.h>
#include <stdint.h>

const char *vinext_ios_version(void);
size_t      vinext_ios_tts(const char *utf8, float f0_hz, float speed, int16_t *out, size_t cap);
int         vinext_ios_render_sdf(uint8_t *rgba, int w, int h, float yaw, float pitch, float dist, float morph);
int         vinext_ios_crash_json(int opt_in, const char *detail, char *out, size_t cap);
int         vinext_ios_phantom_contract(char *out, size_t cap);
int         vinext_ios_device_profile(int device, int width, int height, int out_values[7]);
int         vinext_ios_route_input(int device, int input, int action, int code,
                                  int x, int y, int axis_x, int axis_y, int out_values[7]);
int         vinext_ios_language_route(const char *utf8, int out_values[4]);

#endif
