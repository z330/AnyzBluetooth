#ifndef DECODE_H
#define DECODE_H
#include "xbox.h"
/* Decodes a report from the pad with this ID. Returns 0 when state was updated. */
int decode_report(uint32_t id, const uint8_t* report, size_t length, DualSenseState* state);
int decode_switch_pro(const uint8_t* report, size_t length, DualSenseState* state);
const char* device_name(uint32_t id);
/* Parses "vvvv:pppp" lines; '#' starts a comment. Returns how many valid IDs were stored. */
unsigned parse_ids(const char* text, size_t length, uint32_t* ids, unsigned capacity);
/* 0 if the payload can allow these IDs together. Two IDs of one vendor do not fit the kernel's checks. */
int check_ids(const uint32_t* ids, unsigned count);
#endif
