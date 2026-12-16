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

int plan_accepts(const IdPlan* plan, uint32_t id) {
    uint32_t vendor = id >> 16, product = id & 0xffff;

    if (!vendor) return 0;
    /* The kernel never tries entry B once the maker matches entry A. */
    if (vendor == plan->a_vendor) return plan->a_family ? product >> 8 == plan->a_product >> 8 : product == plan->a_product;
    return vendor == plan->b_vendor && product >= plan->b_first && product - plan->b_first < plan->b_count;
}

int plan_ids(const uint32_t* ids, unsigned count, IdPlan* plan) {
    uint16_t makers[2] = {0, 0}, low[2] = {0xffff, 0xffff}, high[2] = {0, 0};
    unsigned total[2] = {0, 0};

    if (!count || count > MAX_IDS) return -1;

    for (unsigned i = 0; i < count; ++i) {
        uint16_t vendor = (uint16_t)(ids[i] >> 16), product = (uint16_t)ids[i];

        if (!vendor || !product) return -2;
        if (is_dualshock4(ids[i])) return -3;
        for (unsigned k = 0; k < i; ++k)
            if (ids[k] == ids[i]) return -4;
        unsigned m = !makers[0] || makers[0] == vendor ? 0 : 1;

        if (makers[m] && makers[m] != vendor) return -4;
        makers[m] = vendor;
        if (product < low[m]) low[m] = product;
        if (product > high[m]) high[m] = product;
        ++total[m];
    }

    /* First look for a plan where entry A accepts exactly one ID, then allow a whole family. */
    for (unsigned family = 0; family < 2; ++family) {
        for (unsigned a = 0; a < 3; ++a) { /* 2: entry A is not used. */
            unsigned b = a == 0 ? 1 : 0;

            if (a == 1 && !makers[1]) continue;
            if (a == 2 && makers[1]) continue;
            if (a < 2 && (family ? low[a] >> 8 != high[a] >> 8 : total[a] != 1)) continue;
            int use_b = a == 2 || makers[b];

            if (use_b && high[b] - low[b] > 126) continue;
            IdPlan next = {0, 0, 0, 0, 0, 0};

            if (a < 2) {
                next.a_vendor = makers[a];
                next.a_product = low[a];
                next.a_family = (uint8_t)family;
            }

            if (use_b) {
                next.b_vendor = makers[b];
                next.b_first = low[b];
                next.b_count = (uint8_t)(high[b] - low[b] + 1);
            }

            /* The console's own controller must keep its normal handling. */
            if (plan_accepts(&next, 0x054c05c4) || plan_accepts(&next, 0x054c09cc)) continue;
            *plan = next;
            return 0;
        }
    }

    return -4;
}
