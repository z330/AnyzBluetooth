/* Runs on the build computer: checks the app's logic, and writes each screen as a PPM picture. */
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../src/ui.h"
#include "../../payload/src/ids.c"

static void shot(const Ui* ui, const char* dir, const char* name) {
    static uint32_t pixels[SCREEN_W * SCREEN_H];
    char path[512];

    ui_draw(ui, pixels);
    snprintf(path, sizeof(path), "%s/%s.ppm", dir, name);
    FILE* f = fopen(path, "wb");
    assert(f);
    fprintf(f, "P6\n%d %d\n255\n", SCREEN_W, SCREEN_H);
    for (int i = 0; i < SCREEN_W * SCREEN_H; ++i) fwrite((uint8_t[]){pixels[i] >> 16 & 255, pixels[i] >> 8 & 255, pixels[i] & 255}, 1, 3, f);
    fclose(f);
}

int main(int argc, char** argv) {
    assert(argc == 2);
    static const char running[] =
        "state=running\nversion=1.0.0\nfirmware=10010001\nclock=1797397000\nallow=045e:02fd\n"
        "pad=045e:02fd 1 00004000 5993 0\npad=057e:2009 0 00000000 0 12\nunknown=057e:2009 3081f00080\n"
        "device=045e:02fd 0011223344aa 1 0\ndevice=057e:2009 0011223344bb 0 14\ndevice=054c:09cc 0011223344cc 1 0\n";
    Ui ui = {.allow = {0x045e02fd}, .allow_count = 1, .pad = {.lx = 128, .ly = 128, .rx = 128, .ry = 128}};

    shot(&ui, argv[1], "home_off");
    assert(ui_input(&ui, KEY_CROSS) == ACTION_START);
    status_parse(running, &ui.status);
    assert(ui.status.running && ui.status.firmware == 0x10010001 && ui.status.controller_count == 2 && ui.status.device_count == 3);
    assert(ui.status.controllers[1].rejected == 12 && !strcmp(ui.status.controllers[1].unknown, "3081f00080"));
    assert(ui.status.devices[1].id == 0x057e2009 && ui.status.devices[1].seconds_ago == 14);
    shot(&ui, argv[1], "home_on");
    assert(ui_input(&ui, KEY_CROSS) == ACTION_STOP);

    assert(ui_input(&ui, KEY_R1) == ACTION_NONE && ui.tab == TAB_DEVICES);
    ui_input(&ui, KEY_DOWN);
    assert(ui_input(&ui, KEY_CROSS) == ACTION_SAVE && ui.allow_count == 2 && ui.allow[1] == 0x057e2009);
    shot(&ui, argv[1], "devices");
    ui_input(&ui, KEY_DOWN);
    assert(ui_input(&ui, KEY_CROSS) == ACTION_NONE && ui.allow_count == 2); /* DualShock 4 */
    ui_input(&ui, KEY_DOWN);
    assert(ui.row == 0 && ui_input(&ui, KEY_CROSS) == ACTION_SAVE && ui.allow_count == 1 && ui.allow[0] == 0x057e2009);

    ui_input(&ui, KEY_R1);
    ui.row = 6;
    ui_input(&ui, KEY_CROSS);
    assert(ui.editing && ui.edit_id == 0x045e0000);
    ui_input(&ui, KEY_LEFT);
    ui_input(&ui, KEY_DOWN);
    assert(ui.edit_id == 0x045e000f);
    shot(&ui, argv[1], "allowed_edit");
    assert(ui_input(&ui, KEY_CROSS) == ACTION_SAVE && ui.allow[1] == 0x045e000f && !ui.editing);
    ui.row = 0;
    assert(ui_input(&ui, KEY_CROSS) == ACTION_NONE && ui.message_is_error); /* too far from 045e:000f */
    ui.allow_count = 0;

    /* All but the DualSense fit together, and then it is refused until one maker is gone. */
    for (ui.row = 0; ui.row < 5; ++ui.row) assert(ui_input(&ui, KEY_CROSS) == ACTION_SAVE);
    assert(ui.allow_count == 5 && ui_input(&ui, KEY_CROSS) == ACTION_NONE && ui.message_is_error);
    shot(&ui, argv[1], "allowed");
    ui.row = 10;
    assert(ui_input(&ui, KEY_CROSS) == ACTION_NONE && ui.allow_count == 5); /* built in */
    shot(&ui, argv[1], "allowed_end");

    /* From every set the app can reach, every ID can be removed, and any ID fits once the list is empty. */
    for (unsigned set = 0; set < 64; ++set) {
        ui.allow_count = 0;
        for (ui.row = 0; ui.row < 6; ++ui.row)
            if (set >> ui.row & 1) ui_input(&ui, KEY_CROSS);
        for (ui.row = 0; ui.row < 6; ++ui.row) {
            unsigned count = ui.allow_count;
            Action action = ui_input(&ui, KEY_CROSS);
            assert(action == (ui.allow_count == count ? ACTION_NONE : ACTION_SAVE));
            if (ui.allow_count > count) ui_input(&ui, KEY_CROSS);
            else if (ui.allow_count < count) assert(ui_input(&ui, KEY_CROSS) == ACTION_SAVE); /* back again */
            assert(ui.allow_count == count);
        }
        while (ui.allow_count) {
            for (ui.row = 0; ui.row < 6; ++ui.row) {
                unsigned count = ui.allow_count;
                ui_input(&ui, KEY_CROSS);
                if (ui.allow_count > count) ui_input(&ui, KEY_CROSS);
            }
        }
        for (ui.row = 0; ui.row < 6; ++ui.row) assert(ui_input(&ui, KEY_CROSS) == ACTION_SAVE && ui_input(&ui, KEY_CROSS) == ACTION_SAVE);
    }

    ui.allow[0] = 0x045e02fd;
    ui.allow_count = 1;
    ui_input(&ui, KEY_R1);
    ui.pad = (PadState){KEY_CROSS | KEY_UP, 200, 60, 128, 128, 140, 255, 1};
    shot(&ui, argv[1], "test");
    ui_input(&ui, KEY_R1);
    assert(ui.tab == TAB_HOME);
    ui_input(&ui, KEY_DOWN);
    assert(ui_input(&ui, KEY_CROSS) == ACTION_RECORD);
    status_parse("state=running\npad=045e:02fd 1 00000000 5993 0\npad=057e:2006 1 00000000 80 0 joined\npad=057e:2007 1 00000000 75 0 joined\nrecording=142\n", &ui.status);
    assert(ui.status.recording && ui.status.recorded == 142 && ui.status.controllers[2].joined);
    shot(&ui, argv[1], "recording");
    ui.status.running = 0;
    assert(ui_input(&ui, KEY_CROSS) == ACTION_NONE && ui.message_is_error);
    status_parse("", &ui.status);
    status_parse("state\n=\npad=\ndevice=zz\nallow=1\n", &ui.status);
    assert(!ui.status.running && !ui.status.device_count && !ui.status.controller_count);
    puts("App screens and input passed");
    return 0;
}
