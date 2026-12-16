#include "decode.h"

/* ---- Nintendo ---- */

enum { N_Y = 0x1, N_X = 0x2, N_B = 0x4, N_A = 0x8, N_RSR = 0x10, N_RSL = 0x20, N_R = 0x40, N_ZR = 0x80,
       N_MINUS = 0x100, N_PLUS = 0x200, N_RS = 0x400, N_LS = 0x800, N_HOME = 0x1000, N_CAPTURE = 0x2000,
       N_DOWN = 0x10000, N_UP = 0x20000, N_RIGHT = 0x40000, N_LEFT = 0x80000, N_LSR = 0x100000, N_LSL = 0x200000,
       N_L = 0x400000, N_ZL = 0x800000 };

static const uint32_t hat_directions[9] = {0x10, 0x30, 0x20, 0x60, 0x40, 0xc0, 0x80, 0x90, 0};

static uint32_t map_bits(uint32_t value, const uint32_t (*map)[2], unsigned count) {
    uint32_t out = 0;

    for (unsigned i = 0; i < count; ++i)
        if (value & map[i][0]) out |= map[i][1];
    return out;
}
#define MAP(value, map) map_bits(value, map, sizeof(map) / sizeof(*(map)))

static void finish_triggers(DualSenseState* state) {
    state->l2 = state->buttons & 0x100 ? 255 : 0;
    state->r2 = state->buttons & 0x200 ? 255 : 0;
}

/* Sticks are 12-bit, with a centre that varies from pad to pad. The first resting value is taken as centre. */
static uint8_t stick_axis(unsigned raw, uint16_t* centre, int flip) {
    if (!*centre) *centre = raw > 1600 && raw < 2500 ? (uint16_t)raw : 2048;
    int value = ((int)raw - *centre) * 128 / 1250;

    if (flip) value = -value;
    if (value > -6 && value < 6) value = 0;
    value += 128;

    return (uint8_t)(value < 0 ? 0 : value > 255 ? 255 : value);
}

static uint8_t mirror(uint8_t value) {
    return (uint8_t)(value ? 256 - value > 255 ? 255 : 256 - value : 255);
}

/* Full report, 0x30. Also 0x21, which answers a command and starts the same way. */
static int decode_nintendo_full(uint32_t id, const uint8_t* report, PadMemory* memory, DualSenseState* state) {
    static const uint32_t both[][2] = {
        {N_B, 0x4000}, {N_A, 0x2000}, {N_Y, 0x8000}, {N_X, 0x1000}, {N_L, 0x400}, {N_R, 0x800}, {N_ZL, 0x100},
        {N_ZR, 0x200}, {N_MINUS, 0x100000}, {N_PLUS, 0x8}, {N_LS, 0x2}, {N_RS, 0x4}, {N_HOME, 0x10000},
        {N_CAPTURE, 0x100000}, {N_UP, 0x10}, {N_RIGHT, 0x20}, {N_DOWN, 0x40}, {N_LEFT, 0x80}};
    /* One Joy-Con held sideways, rail up: buttons by where they end up. */
    static const uint32_t left_alone[][2] = {
        {N_LEFT, 0x4000}, {N_DOWN, 0x2000}, {N_UP, 0x8000}, {N_RIGHT, 0x1000}, {N_LSL, 0x400}, {N_LSR, 0x800},
        {N_L, 0x100}, {N_ZL, 0x200}, {N_MINUS, 0x8}, {N_LS, 0x2}, {N_CAPTURE, 0x10000}};
    static const uint32_t right_alone[][2] = {
        {N_A, 0x4000}, {N_X, 0x2000}, {N_B, 0x8000}, {N_Y, 0x1000}, {N_RSL, 0x400}, {N_RSR, 0x800},
        {N_ZR, 0x100}, {N_R, 0x200}, {N_PLUS, 0x8}, {N_RS, 0x2}, {N_HOME, 0x10000}};
    uint32_t bits = (uint32_t)report[3] | (uint32_t)report[4] << 8 | (uint32_t)report[5] << 16;
    const uint8_t *l = report + 6, *r = report + 9;
    DualSenseState result = {.left_x = 128, .left_y = 128, .right_x = 128, .right_y = 128};

    if (id != JOYCON_R) {
        result.left_x = stick_axis(l[0] | (l[1] & 15u) << 8, &memory->centre[0], 0);
        result.left_y = stick_axis(l[1] >> 4 | (unsigned)l[2] << 4, &memory->centre[1], 1);
    }

    if (id != JOYCON_L) {
        result.right_x = stick_axis(r[0] | (r[1] & 15u) << 8, &memory->centre[2], 0);
        result.right_y = stick_axis(r[1] >> 4 | (unsigned)r[2] << 4, &memory->centre[3], 1);
    }

    result.buttons = MAP(bits, both);

    if (memory->alone && id == JOYCON_L) {
        uint8_t x = result.left_x, y = result.left_y;

        result.buttons = MAP(bits, left_alone);
        result.left_x = y;
        result.left_y = mirror(x);
    } else if (memory->alone && id == JOYCON_R) {
        uint8_t x = result.right_x, y = result.right_y;

        result.buttons = MAP(bits, right_alone);
        result.left_x = mirror(y);
        result.left_y = x;
        result.right_x = result.right_y = 128;
    }

    finish_triggers(&result);
    *state = result;

    return 0;
}

/* Short report, 0x3f, sent until the pad is told to send full ones. */
static int decode_nintendo_short(uint32_t id, const uint8_t* report, DualSenseState* state) {
    static const uint32_t face[][2] = {{0x1, 0x4000}, {0x2, 0x2000}, {0x4, 0x8000}, {0x8, 0x1000}, {0x10, 0x400}, {0x20, 0x800}};
    static const uint32_t pro[][2] = {{0x40, 0x100}, {0x80, 0x200}, {0x100, 0x100000}, {0x200, 0x8}, {0x400, 0x2},
                                      {0x800, 0x4}, {0x1000, 0x10000}, {0x2000, 0x100000}};
    static const uint32_t single[][2] = {{0x4000, 0x100}, {0x8000, 0x200}, {0x300, 0x8}, {0xc00, 0x2}, {0x3000, 0x10000}};
    uint32_t bits = (uint32_t)report[1] | (uint32_t)report[2] << 8;
    DualSenseState result = {.left_x = 128, .left_y = 128, .right_x = 128, .right_y = 128};

    if (report[3] > 8) return -1;
    result.buttons = MAP(bits, face);

    if (id == SWITCH_PRO) {
        result.buttons |= MAP(bits, pro) | hat_directions[report[3]];
        result.left_x = report[5];
        result.left_y = report[7];
        result.right_x = report[9];
        result.right_y = report[11];
    } else {
        /* A Joy-Con's stick arrives as eight directions here. */
        uint32_t hat = hat_directions[report[3]];

        result.buttons |= MAP(bits, single);
        result.left_x = hat & 0x20 ? 255 : hat & 0x80 ? 0 : 128;
        result.left_y = hat & 0x40 ? 255 : hat & 0x10 ? 0 : 128;
    }

    finish_triggers(&result);
    *state = result;

    return 0;
}

static int decode_nintendo(uint32_t id, const uint8_t* report, size_t length, PadMemory* memory, DualSenseState* state) {
    if (length >= 12 && (report[0] == 0x30 || report[0] == 0x21)) {
        memory->full = 1;
        return decode_nintendo_full(id, report, memory, state);
    }

    return length == 12 && report[0] == 0x3f ? decode_nintendo_short(id, report, state) : -1;
}

void nintendo_command(uint8_t out[NINTENDO_COMMAND_SIZE], uint8_t counter, uint8_t command, uint8_t argument) {
    static const uint8_t still[8] = {0x00, 0x01, 0x40, 0x40, 0x00, 0x01, 0x40, 0x40};

    out[0] = 0x01;
    out[1] = counter & 15;
    for (unsigned i = 0; i < 8; ++i) out[2 + i] = still[i];
    out[10] = command;
    out[11] = argument;
}

void join_joycons(const DualSenseState* left, const DualSenseState* right, DualSenseState* out) {
    *out = *left;
    out->buttons |= right->buttons;
    out->right_x = right->right_x;
    out->right_y = right->right_y;
    out->r2 = right->r2;
}

int decode_report(uint32_t id, const uint8_t* report, size_t length, PadMemory* memory, DualSenseState* state) {
    if (!report || !length || !memory || !state) return -1;
    if (id >> 16 == 0x054c) return dualsense_decode_bluetooth(report, length, state);
    if (id >> 16 == 0x057e) return decode_nintendo(id, report, length, memory, state);
    /* Many third-party pads copy the Xbox layout, so it is the one to try for the rest. */
    return xbox_decode_bluetooth(report, length, state);
}
