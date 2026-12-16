#include "decode.h"

static int hex_digit(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

unsigned parse_ids(const char* text, size_t length, uint32_t* ids, unsigned capacity) {
    unsigned count = 0;
    size_t at = 0;

    while (at < length && count < capacity) {
        uint32_t id = 0;
        unsigned digits = 0;

        while (at < length && digits < 9) {
            int digit = hex_digit(text[at]);

            if (digits == 4 ? text[at] != ':' : digit < 0) break;
            if (digits != 4) id = id << 4 | (uint32_t)digit;
            ++digits;
            ++at;
        }

        int ended = at == length || text[at] == '\n' || text[at] == '\r' || text[at] == ' ' || text[at] == '#';

        if (digits == 9 && ended) ids[count++] = id;
        while (at < length && text[at] != '\n') ++at;
        ++at;
    }

    return count;
}

int check_ids(const uint32_t* ids, unsigned count) {
    if (!count || count > 2) return -1;

    for (unsigned i = 0; i < count; ++i) {
        if (!(ids[i] >> 16) || !(ids[i] & 0xffff)) return -2;
        /* The DualShock 4 already works; taking it over would break it. */
        if (ids[i] == 0x054c05c4 || ids[i] == 0x054c09cc) return -3;
    }

    if (count == 2 && ids[0] >> 16 == ids[1] >> 16) return -4;
    return 0;
}

const char* device_name(uint32_t id) {
    switch (id) {
        case 0x045e02fd: return "Xbox One S controller";
        case 0x045e02e0: return "Xbox One S controller (older firmware)";
        case 0x045e0b13: return "Xbox Series controller";
        case 0x057e2009: return "Switch Pro Controller";
        case 0x054c0ce6: return "DualSense";
        case 0x054c0df2: return "DualSense Edge";
        case 0x054c05c4: return "DualShock 4";
        case 0x054c09cc: return "DualShock 4 (new model)";
        case 0x044f1000: return "Thrustmaster (built in)";
        case 0x06f8e051:
        case 0x06f8e052: return "Hercules/Guillemot (built in)";
        default: return "Unknown device";
    }
}

static unsigned read_u16(const uint8_t* data) {
    return (unsigned)data[0] | ((unsigned)data[1] << 8);
}

/* The short report (0x3f) that the pad sends until a console switches it to full reports. */
int decode_switch_pro(const uint8_t* report, size_t length, DualSenseState* state) {
    static const uint32_t directions[9] = {0x10, 0x30, 0x20, 0x60, 0x40, 0xc0, 0x80, 0x90, 0};

    if (!report || !state || length != 12 || report[0] != 0x3f || report[3] > 8) return -1;
    DualSenseState result = {0};
    unsigned a = report[1], b = report[2];

    result.buttons = directions[report[3]];
    /* By position, so the bottom button is Cross whatever letter is printed on it. */
    if (a & 0x01) result.buttons |= 0x4000;
    if (a & 0x02) result.buttons |= 0x2000;
    if (a & 0x04) result.buttons |= 0x8000;
    if (a & 0x08) result.buttons |= 0x1000;
    if (a & 0x10) result.buttons |= 0x0400;
    if (a & 0x20) result.buttons |= 0x0800;
    if (a & 0x40) result.buttons |= 0x0100;
    if (a & 0x80) result.buttons |= 0x0200;
    if (b & 0x01) result.buttons |= 0x100000;
    if (b & 0x02) result.buttons |= 0x0008;
    if (b & 0x04) result.buttons |= 0x0002;
    if (b & 0x08) result.buttons |= 0x0004;
    if (b & 0x10) result.buttons |= 0x10000;
    result.l2 = a & 0x40 ? 255 : 0;
    result.r2 = a & 0x80 ? 255 : 0;
    result.left_x = (uint8_t)(read_u16(report + 4) >> 8);
    result.left_y = (uint8_t)(read_u16(report + 6) >> 8);
    result.right_x = (uint8_t)(read_u16(report + 8) >> 8);
    result.right_y = (uint8_t)(read_u16(report + 10) >> 8);
    *state = result;

    return 0;
}

int decode_report(uint32_t id, const uint8_t* report, size_t length, DualSenseState* state) {
    if (id >> 16 == 0x054c) return dualsense_decode_bluetooth(report, length, state);
    if (id >> 16 == 0x057e) return decode_switch_pro(report, length, state);
    /* Many third-party pads copy the Xbox layout, so it is the one to try for the rest. */
    return xbox_decode_bluetooth(report, length, state);
}
