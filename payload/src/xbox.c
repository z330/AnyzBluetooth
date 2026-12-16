#include "xbox.h"

static unsigned read_u16(const uint8_t* data) {
    return (unsigned)data[0] | ((unsigned)data[1] << 8);
}

int xbox_decode_bluetooth(const uint8_t* report, size_t length, DualSenseState* state) {
    /* Hat: 0 is centred, then 1-8 clockwise from up. */
    static const uint32_t directions[9] = {0, 0x10, 0x30, 0x20, 0x60, 0x40, 0xc0, 0x80, 0x90};

    if (!report || !state) return -1;

    /* The Xbox button has a report of its own; everything else keeps its last value. */
    if (length == 2 && report[0] == 0x02) {
        state->buttons = (state->buttons & ~0x10000u) | (report[1] & 1 ? 0x10000u : 0);
        return 0;
    }

    if (length != 17 || report[0] != 0x01) return -1;
    unsigned direction = report[13] & 15;

    if (direction > 8) return -3;
    unsigned left = read_u16(report + 9) & 0x3ff;
    unsigned right = read_u16(report + 11) & 0x3ff;
    unsigned buttons = read_u16(report + 14);
    DualSenseState result = {0};

    result.left_x = report[2];
    result.left_y = report[4];
    result.right_x = report[6];
    result.right_y = report[8];
    result.l2 = (uint8_t)(left >> 2);
    result.r2 = (uint8_t)(right >> 2);
    result.buttons = directions[direction] | (state->buttons & 0x10000u);
    if (buttons & 0x0001) result.buttons |= 0x4000;   /* A: Cross */
    if (buttons & 0x0002) result.buttons |= 0x2000;   /* B: Circle */
    if (buttons & 0x0008) result.buttons |= 0x8000;   /* X: Square */
    if (buttons & 0x0010) result.buttons |= 0x1000;   /* Y: Triangle */
    if (buttons & 0x0040) result.buttons |= 0x0400;   /* LB: L1 */
    if (buttons & 0x0080) result.buttons |= 0x0800;   /* RB: R1 */
    if (result.l2 > 30) result.buttons |= 0x0100;     /* LT: L2 */
    if (result.r2 > 30) result.buttons |= 0x0200;     /* RT: R2 */
    if (buttons & 0x0800) result.buttons |= 0x0008;   /* Menu: Options */
    if (buttons & 0x2000) result.buttons |= 0x0002;   /* Left stick: L3 */
    if (buttons & 0x4000) result.buttons |= 0x0004;   /* Right stick: R3 */
    if (report[16] & 1) result.buttons |= 0x100000;   /* View: touchpad click */
    *state = result;

    return 0;
}

void xbox_rumble_bluetooth(uint8_t report[XBOX_RUMBLE_SIZE], uint8_t large, uint8_t small) {
    for (unsigned i = 0; i < XBOX_RUMBLE_SIZE; ++i) report[i] = 0;
    report[0] = 0x03;
    report[1] = 0x03; /* Both main motors; the trigger motors stay off. */
    report[4] = (uint8_t)(large * 100u / 255u);
    report[5] = (uint8_t)(small * 100u / 255u);
    report[6] = 0xff;
}
