#include "ids.h"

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

int is_dualshock4(uint32_t id) {
    return id == 0x054c05c4 || id == 0x054c09cc;
}

int plan_ids(const uint32_t* ids, unsigned count, IdPlan* plan) {
    if (!count || count > MAX_IDS) return -1;

    for (unsigned i = 0; i < count; ++i) {
        if (!(ids[i] >> 16) || !(ids[i] & 0xffff)) return -2;
        if (is_dualshock4(ids[i])) return -3;
        for (unsigned k = 0; k < i; ++k)
            if (ids[k] == ids[i]) return -4;
    }

    if (count == 1) {
        *plan = (IdPlan){ids[0], 0, 0};
        return 0;
    }

    /* Put each ID in entry A in turn and see whether entry B can hold the rest. */
    for (unsigned a = 0; a <= count; ++a) {
        uint32_t low = 0xffffffffu, high = 0;
        unsigned rest = 0;

        for (unsigned i = 0; i < count; ++i) {
            if (i == a) continue;
            if (ids[i] < low) low = ids[i];
            if (ids[i] > high) high = ids[i];
            ++rest;
        }

        if (rest > 2 || high - low > 1 || low >> 16 != high >> 16) continue;
        /* A match on A's vendor never reaches B, so the two must differ. */
        if (a < count && ids[a] >> 16 == low >> 16) continue;
        *plan = (IdPlan){a < count ? ids[a] : 0, low, rest == 2};
        return 0;
    }

    return -4;
}
