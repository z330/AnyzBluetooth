#ifndef UI_H
#define UI_H
#include <stdint.h>
#include "../../payload/src/ids.h"

#define SCREEN_W 1920
#define SCREEN_H 1080
#define MAX_ALLOW MAX_IDS
#define MAX_DEVICES 16
#define MAX_CONTROLLERS 4

enum { KEY_L3 = 0x2, KEY_R3 = 0x4, KEY_OPTIONS = 0x8, KEY_UP = 0x10, KEY_RIGHT = 0x20, KEY_DOWN = 0x40, KEY_LEFT = 0x80,
       KEY_L2 = 0x100, KEY_R2 = 0x200, KEY_L1 = 0x400, KEY_R1 = 0x800, KEY_TRIANGLE = 0x1000, KEY_CIRCLE = 0x2000,
       KEY_CROSS = 0x4000, KEY_SQUARE = 0x8000, KEY_TOUCH = 0x100000 };

typedef struct {
    uint32_t id;
    char address[13];
    int present;
    unsigned seconds_ago;
} Device;

typedef struct {
    uint32_t id;
    int connected, joined; /* joined: one half of a pair of Joy-Cons. */
    uint32_t buttons;
    unsigned reports, rejected;
    char unknown[81]; /* Last report the payload could not read, in hex. */
} Controller;

/* What the payload last wrote to its status file. */
typedef struct {
    int running, failed, recording, outdated; /* outdated: not the payload this app carries. */
    unsigned recorded;
    uint32_t firmware;
    uint32_t allow[MAX_ALLOW];
    unsigned allow_count;
    Device devices[MAX_DEVICES];
    unsigned device_count;
    Controller controllers[MAX_CONTROLLERS];
    unsigned controller_count;
    long clock;
} Status;

typedef struct {
    uint32_t buttons;
    uint8_t lx, ly, rx, ry, l2, r2;
    int connected;
} PadState;

typedef enum { TAB_HOME, TAB_DEVICES, TAB_ALLOW, TAB_TEST, TAB_COUNT } Tab;
typedef enum { ACTION_NONE, ACTION_START, ACTION_STOP, ACTION_SAVE, ACTION_RECORD } Action;

typedef struct {
    Tab tab;
    int row, editing, digit;
    uint32_t edit_id;
    uint32_t allow[MAX_ALLOW]; /* The list being edited; saved on every change. */
    unsigned allow_count;
    Status status;
    PadState pad;
    char message[160];
    int message_is_error;
} Ui;

void status_parse(const char* text, Status* status);
/* Applies newly pressed keys. Returns what the app should do. */
Action ui_input(Ui* ui, uint32_t pressed);
void ui_message(Ui* ui, int is_error, const char* text);
/* Draws the whole screen as 0x80RRGGBB pixels. */
void ui_draw(const Ui* ui, uint32_t* pixels);
#endif
