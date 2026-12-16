#ifndef XBOX_H
#define XBOX_H
#include <stddef.h>
#include <stdint.h>
#include "dualsense.h"
#define XBOX_VENDOR 0x045e
#define XBOX_PRODUCT 0x02fd
#define XBOX_RUMBLE_SIZE 9
/* Updates state from input report 1 (17 bytes with its ID: sticks, triggers, buttons) or
 * 2 (2 bytes: Xbox button) of the Xbox One S pad, controller firmware 9.03.
 * state must hold the previous state; it is left alone when the report is rejected. */
int xbox_decode_bluetooth(const uint8_t* report, size_t length, DualSenseState* state);
/* Motor strengths are 0-255, as the PS4 gives them. The pad stops by itself after about 2.5 s. */
void xbox_rumble_bluetooth(uint8_t report[XBOX_RUMBLE_SIZE], uint8_t large, uint8_t small);
#endif
