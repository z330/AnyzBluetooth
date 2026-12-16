#ifndef IDS_H
#define IDS_H
#include <stddef.h>
#include <stdint.h>
/* Controller IDs, shared by the payload and the app. An ID is vendor << 16 | product. */
#define MAX_IDS 3

/* The kernel has two third-party entries: A holds one ID, B holds one or two neighbouring IDs. */
typedef struct {
    uint32_t a, b;
    int b_pair; /* B also holds b + 1. */
} IdPlan;

/* Parses "vvvv:pppp" lines; '#' starts a comment. Returns how many valid IDs were stored. */
unsigned parse_ids(const char* text, size_t length, uint32_t* ids, unsigned capacity);
/* 0 if these IDs fit together; -1 bad count, -2 incomplete ID, -3 works already, -4 do not fit. */
int plan_ids(const uint32_t* ids, unsigned count, IdPlan* plan);
int is_dualshock4(uint32_t id);
#endif
