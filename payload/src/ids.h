#ifndef IDS_H
#define IDS_H
#include <stddef.h>
#include <stdint.h>
/* Controller IDs, shared by the payload and the app. An ID is vendor << 16 | product. */
#define MAX_IDS 8

/* The kernel has two third-party entries, and each can serve one maker. Entry A accepts one product,
 * or every product with the same upper byte. Entry B accepts a run of up to 127 products. */
typedef struct {
    uint16_t a_vendor, a_product, b_vendor, b_first;
    uint8_t a_family, b_count; /* A vendor of 0 means the entry is left alone. */
} IdPlan;

/* Parses "vvvv:pppp" lines; '#' starts a comment. Returns how many valid IDs were stored. */
unsigned parse_ids(const char* text, size_t length, uint32_t* ids, unsigned capacity);
/* 0 if these IDs fit together; -1 bad count, -2 incomplete ID, -3 works already, -4 do not fit. */
int plan_ids(const uint32_t* ids, unsigned count, IdPlan* plan);
int plan_accepts(const IdPlan* plan, uint32_t id);
int is_dualshock4(uint32_t id);
#endif
