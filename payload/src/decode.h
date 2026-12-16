#ifndef DECODE_H
#define DECODE_H
#include "xbox.h"
#define JOYCON_L 0x057e2006u
#define JOYCON_R 0x057e2007u
#define SWITCH_PRO 0x057e2009u
#define NINTENDO_COMMAND_SIZE 12

/* What a pad's decoder has to remember between reports. */
typedef struct {
    uint16_t centre[4];
    int full;  /* A Nintendo pad has switched to full reports. */
    int alone; /* A Joy-Con without its other half: held sideways. */
} PadMemory;

/* Decodes a report from the pad with this ID. Returns 0 when state was updated. */
int decode_report(uint32_t id, const uint8_t* report, size_t length, PadMemory* memory, DualSenseState* state);
/* Command 0x03 with 0x30 asks for full reports; 0x30 sets the player lights. */
void nintendo_command(uint8_t out[NINTENDO_COMMAND_SIZE], uint8_t counter, uint8_t command, uint8_t argument);
/* Makes one controller out of a left and a right Joy-Con. */
void join_joycons(const DualSenseState* left, const DualSenseState* right, DualSenseState* out);
#endif
