#include "ui.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../../payload/src/anyzbt.h"
#include "font.h"

#define RGB(r, g, b) (0x80000000u | (uint32_t)(r) << 16 | (uint32_t)(g) << 8 | (uint32_t)(b))
#define BACKGROUND RGB(14, 17, 27)
#define PANEL RGB(25, 30, 46)
#define PANEL_ON RGB(38, 52, 92)
#define LINE RGB(52, 60, 86)
#define WHITE RGB(240, 243, 250)
#define MUTED RGB(156, 165, 190)
#define BLUE RGB(94, 155, 255)
#define GREEN RGB(84, 214, 132)
#define RED RGB(255, 112, 112)
#define AMBER RGB(255, 196, 84)

static const struct {
    uint32_t id;
    const char* name;
} presets[] = {{0x045e02fd, "Xbox One S controller"}, {0x045e02e0, "Xbox One S (older firmware)"},
               {0x057e2006, "Joy-Con (left)"}, {0x057e2007, "Joy-Con (right)"},
               {0x057e2009, "Switch Pro Controller"}, {0x054c0ce6, "DualSense"}};
#define PRESETS ((int)(sizeof(presets) / sizeof(*presets)))

/* What the PS4 accepts by itself. */
static const struct {
    uint32_t id;
    const char* name;
} builtin[] = {{0x054c05c4, "DualShock 4"}, {0x054c09cc, "DualShock 4 (second version)"}, {0x044f1000, "Thrustmaster"},
               {0x06f8e051, "Hercules / Guillemot"}, {0x06f8e052, "Hercules / Guillemot"}};
#define BUILTINS ((int)(sizeof(builtin) / sizeof(*builtin)))
#define ENTER_ROW PRESETS
#define ALLOW_ROWS (PRESETS + 1 + BUILTINS)
#define ROWS_SHOWN 7

/* ---- Status file ---- */

static uint32_t read_id(const char* text) {
    unsigned vendor = 0, product = 0;

    return sscanf(text, "%4x:%4x", &vendor, &product) == 2 ? vendor << 16 | product : 0;
}

void status_parse(const char* text, Status* status) {
    char line[256];

    memset(status, 0, sizeof(*status));

    while (*text) {
        size_t length = strcspn(text, "\n");
        size_t kept = length < sizeof(line) - 1 ? length : sizeof(line) - 1;

        memcpy(line, text, kept);
        line[kept] = 0;
        text += length + (text[length] == '\n');
        char* value = strchr(line, '=');

        if (!value) continue;
        *value++ = 0;

        if (!strcmp(line, "state")) {
            status->running = !strcmp(value, "running");
            status->failed = !strcmp(value, "failed");
        } else if (!strcmp(line, "version"))
            status->outdated = strcmp(value, ANYZBT_VERSION) != 0;
        else if (!strcmp(line, "firmware"))
            status->firmware = (uint32_t)strtoul(value, 0, 16);
        else if (!strcmp(line, "recording")) {
            status->recording = 1;
            status->recorded = (unsigned)strtoul(value, 0, 10);
        } else if (!strcmp(line, "clock"))
            status->clock = strtol(value, 0, 10);
        else if (!strcmp(line, "allow") && status->allow_count < MAX_ALLOW)
            status->allow[status->allow_count++] = read_id(value);
        else if (!strcmp(line, "pad") && status->controller_count < MAX_CONTROLLERS) {
            Controller* c = &status->controllers[status->controller_count];
            unsigned buttons = 0;

            c->id = read_id(value);
            if (sscanf(value, "%*s %d %8x %u %u", &c->connected, &buttons, &c->reports, &c->rejected) == 4) {
                c->buttons = buttons;
                c->joined = strstr(value, " joined") != 0;
                ++status->controller_count;
            }
        } else if (!strcmp(line, "unknown") && status->controller_count)
            sscanf(value, "%*s %80s", status->controllers[status->controller_count - 1].unknown);
        else if (!strcmp(line, "device") && status->device_count < MAX_DEVICES) {
            Device* d = &status->devices[status->device_count];

            d->id = read_id(value);
            if (sscanf(value, "%*s %12s %d %u", d->address, &d->present, &d->seconds_ago) == 3) ++status->device_count;
        }
    }
}

/* ---- What the console does with an ID ---- */

static const char* id_name(uint32_t id) {
    for (int i = 0; i < PRESETS; ++i)
        if (presets[i].id == id) return presets[i].name;
    for (int i = 0; i < BUILTINS; ++i)
        if (builtin[i].id == id) return builtin[i].name;
    if (id >> 16 == 0x045e) return "Microsoft device";
    if (id >> 16 == 0x054c) return "Sony device";
    if (id >> 16 == 0x057e) return "Nintendo device";
    return "Unknown device";
}

static int allowed_at(const Ui* ui, uint32_t id) {
    for (unsigned i = 0; i < ui->allow_count; ++i)
        if (ui->allow[i] == id) return (int)i;
    return -1;
}

static Action toggle(Ui* ui, uint32_t id) {
    char text[160];
    int at = allowed_at(ui, id);

    if (at >= 0) {
        for (unsigned i = (unsigned)at; i + 1 < ui->allow_count; ++i) ui->allow[i] = ui->allow[i + 1];
        --ui->allow_count;
        snprintf(text, sizeof(text), "%04x:%04x is blocked again.", id >> 16, id & 0xffff);
        ui_message(ui, 0, text);
        return ACTION_SAVE;
    }

    if (is_dualshock4(id)) {
        ui_message(ui, 0, "DualShock 4 always works. There is nothing to unblock.");
        return ACTION_NONE;
    }

    if (!(id >> 16) || !(id & 0xffff)) {
        ui_message(ui, 1, "Both halves of the ID must be more than 0000.");
        return ACTION_NONE;
    }

    if (ui->allow_count == MAX_ALLOW) {
        ui_message(ui, 1, "Eight IDs is the most. Block one first.");
        return ACTION_NONE;
    }

    uint32_t wanted[MAX_ALLOW];
    IdPlan plan;

    memcpy(wanted, ui->allow, sizeof(wanted));
    wanted[ui->allow_count] = id;

    if (plan_ids(wanted, ui->allow_count + 1, &plan)) {
        uint32_t other = 0;
        int same = 0;

        for (unsigned i = 0; i < ui->allow_count; ++i) {
            if (ui->allow[i] >> 16 == id >> 16) same = 1;
            if (ui->allow[i] >> 16 != ui->allow[0] >> 16) other = ui->allow[i] >> 16;
        }

        if (other && !same)
            snprintf(text, sizeof(text), "Two makers fit at once. First block every %04x ID, or every %04x ID.", ui->allow[0] >> 16, other);
        else
            snprintf(text, sizeof(text), "That ID is too far from the other %04x IDs to share with them. Block those first.", id >> 16);
        ui_message(ui, 1, text);
        return ACTION_NONE;
    }

    ui->allow[ui->allow_count++] = id;
    snprintf(text, sizeof(text), "%04x:%04x is allowed. Now pair it in Settings > Devices > Bluetooth Devices.", id >> 16, id & 0xffff);
    ui_message(ui, 0, text);

    return ACTION_SAVE;
}

void ui_message(Ui* ui, int is_error, const char* text) {
    snprintf(ui->message, sizeof(ui->message), "%s", text);
    ui->message_is_error = is_error;
}

/* ---- Input ---- */

static int row_count(const Ui* ui) {
    switch (ui->tab) {
        case TAB_HOME: return 2;
        case TAB_DEVICES: return (int)ui->status.device_count;
        case TAB_ALLOW: return ALLOW_ROWS;
        default: return 0;
    }
}

static Action edit_input(Ui* ui, uint32_t pressed) {
    int shift = 28 - 4 * ui->digit;
    uint32_t value = ui->edit_id >> shift & 15;

    if (pressed & KEY_LEFT) ui->digit = (ui->digit + 7) % 8;
    if (pressed & KEY_RIGHT) ui->digit = (ui->digit + 1) % 8;
    if (pressed & KEY_UP) value = (value + 1) & 15;
    if (pressed & KEY_DOWN) value = (value + 15) & 15;
    if (pressed & (KEY_UP | KEY_DOWN)) ui->edit_id = (ui->edit_id & ~(15u << shift)) | value << shift;
    if (pressed & KEY_CIRCLE) ui->editing = 0;

    if (pressed & KEY_CROSS) {
        ui->editing = 0;
        return toggle(ui, ui->edit_id);
    }

    return ACTION_NONE;
}

Action ui_input(Ui* ui, uint32_t pressed) {
    if (!pressed) return ACTION_NONE;
    if (ui->editing) return edit_input(ui, pressed);

    if (pressed & (KEY_L1 | KEY_R1)) {
        ui->tab = (Tab)((ui->tab + (pressed & KEY_R1 ? 1 : TAB_COUNT - 1)) % TAB_COUNT);
        ui->row = 0;
        ui->message[0] = 0;
        return ACTION_NONE;
    }

    int rows = row_count(ui);

    if (ui->row >= rows) ui->row = rows ? rows - 1 : 0;
    if (rows && pressed & KEY_UP) ui->row = (ui->row + rows - 1) % rows;
    if (rows && pressed & KEY_DOWN) ui->row = (ui->row + 1) % rows;
    if (!(pressed & KEY_CROSS)) return ACTION_NONE;

    if (ui->tab == TAB_HOME && ui->row == 1) {
        if (ui->status.running) return ACTION_RECORD;
        ui_message(ui, 1, "Start AnyzBluetooth first, then record.");
        return ACTION_NONE;
    }

    if (ui->tab == TAB_HOME) return ui->status.running ? ACTION_STOP : ACTION_START;
    if (ui->tab == TAB_DEVICES && rows) return toggle(ui, ui->status.devices[ui->row].id);

    if (ui->tab == TAB_ALLOW) {
        if (ui->row < PRESETS) return toggle(ui, presets[ui->row].id);

        if (ui->row > ENTER_ROW) {
            ui_message(ui, 0, "Built into the PS4. It needs no help from AnyzBluetooth.");
            return ACTION_NONE;
        }

        ui->editing = 1;
        ui->digit = 0;
        if (!ui->edit_id) ui->edit_id = 0x045e0000;
    }

    return ACTION_NONE;
}

/* ---- Drawing ---- */

static void fill(uint32_t* p, int x, int y, int w, int h, uint32_t color) {
    for (int row = y < 0 ? 0 : y; row < y + h && row < SCREEN_H; ++row)
        for (int col = x < 0 ? 0 : x; col < x + w && col < SCREEN_W; ++col) p[row * SCREEN_W + col] = color;
}

static void panel(uint32_t* p, int x, int y, int w, int h, uint32_t color) {
    static const int inset[8] = {8, 5, 4, 3, 2, 1, 1, 0};

    for (int i = 0; i < h; ++i) {
        int edge = i < h - 1 - i ? i : h - 1 - i;
        int cut = edge < 8 ? inset[edge] : 0;

        fill(p, x + cut, y + i, w - 2 * cut, 1, color);
    }
}

static uint32_t blend(uint32_t under, uint32_t over, unsigned amount) {
    uint32_t out = 0x80000000u;

    for (int shift = 0; shift < 24; shift += 8) {
        unsigned a = under >> shift & 255, b = over >> shift & 255;

        out |= ((a * (255 - amount) + b * amount) / 255) << shift;
    }

    return out;
}

static int text_width(const Font* font, const char* text) {
    int width = 0;

    for (; *text; ++text)
        if (*text >= 32 && *text < 127) width += font->glyphs[*text - 32].advance;
    return width;
}

static int draw_text(uint32_t* p, const Font* font, int x, int y, uint32_t color, const char* text) {
    for (; *text; ++text) {
        if (*text < 32 || *text >= 127) continue;
        const Glyph* g = &font->glyphs[*text - 32];

        for (int row = 0; row < g->height; ++row)
            for (int col = 0; col < g->width; ++col) {
                unsigned amount = font->coverage[g->offset + (unsigned)(row * g->width + col)];
                int px = x + g->left + col, py = y + g->top + row;

                if (amount && px >= 0 && px < SCREEN_W && py >= 0 && py < SCREEN_H)
                    p[py * SCREEN_W + px] = blend(p[py * SCREEN_W + px], color, amount);
            }

        x += g->advance;
    }

    return x;
}

static void tag(uint32_t* p, int right, int y, uint32_t color, const char* text) {
    int w = text_width(&font_small, text) + 36;

    panel(p, right - w, y, w, 44, blend(PANEL, color, 50));
    draw_text(p, &font_small, right - w + 18, y + 6, color, text);
}

static void id_text(char* out, size_t size, uint32_t id) {
    snprintf(out, size, "%04x:%04x", id >> 16, id & 0xffff);
}

static void device_row(uint32_t* p, int y, int selected, uint32_t id, const char* name, const char* detail, uint32_t color, const char* state) {
    char text[16];

    panel(p, 80, y, 1760, 78, selected ? PANEL_ON : PANEL);
    if (selected) fill(p, 80, y + 14, 6, 50, BLUE);
    id_text(text, sizeof(text), id);
    draw_text(p, &font_mono, 112, y + 20, WHITE, text);
    draw_text(p, &font_text, 330, y + 20, WHITE, name);
    if (detail) draw_text(p, &font_small, 900, y + 24, MUTED, detail);
    tag(p, 1812, y + 17, color, state);
}

static void draw_home(const Ui* ui, uint32_t* p) {
    const Status* s = &ui->status;
    char text[200], id[16];
    uint32_t color = s->running ? GREEN : s->failed ? RED : AMBER;

    panel(p, 80, 250, 1760, 150, PANEL);
    fill(p, 112, 300, 22, 50, color);
    draw_text(p, &font_bold, 160, 278, WHITE, s->running ? "AnyzBluetooth is running" : s->failed ? "AnyzBluetooth could not start" : "AnyzBluetooth is off");
    draw_text(p, &font_text, 160, 328, MUTED,
              s->running && s->outdated ? "An older version is running. Press Stop, then Start, to use this one."
              : s->running ? "Allowed controllers can connect until the PS4 is fully restarted."
              : s->failed ? "Details are in /data/anyzbt/log.txt. Restarting the PS4 always undoes every change."
                          : "Turn on BinLoader Server in GoldHEN, then press Start.");

    const char* labels[2] = {s->running ? "X   Stop" : "X   Start", s->recording ? "X   Stop recording" : "X   Record controller data"};

    for (int i = 0; i < 2; ++i) {
        int x = 80 + i * 620, w = 590, on = ui->row == i;

        panel(p, x, 424, w, 84, on ? BLUE : PANEL);
        draw_text(p, &font_bold, x + (w - text_width(&font_bold, labels[i])) / 2, 446, on ? RGB(10, 14, 26) : WHITE, labels[i]);
    }

    if (s->recording) {
        fill(p, 1340, 452, 24, 24, RED);
        snprintf(text, sizeof(text), "Recording: %u reports", s->recorded);
        draw_text(p, &font_text, 1380, 444, WHITE, text);
    }

    draw_text(p, &font_bold, 80, 552, WHITE, "Controllers");
    int y = 600;

    for (unsigned i = 0; i < s->controller_count && i < 3; ++i, y += 84) {
        const Controller* c = &s->controllers[i];

        snprintf(text, sizeof(text), "%u inputs%s", c->reports, c->joined ? ", joined as one controller" : "");
        device_row(p, y, 0, c->id, id_name(c->id), text, c->connected ? GREEN : c->rejected ? AMBER : MUTED,
                   c->connected ? "Connected" : c->rejected ? "Buttons not understood" : "Waiting for input");
    }

    if (!s->controller_count) {
        draw_text(p, &font_text, 80, y + 6, MUTED, s->running ? "None yet. Press a button on a paired controller, or pair a new one." : "None.");
        y += 60;
    }

    char allow[160] = "Allowed: ";

    for (unsigned i = 0; i < ui->allow_count; ++i) {
        id_text(id, sizeof(id), ui->allow[i]);
        strcat(allow, i ? ", " : "");
        strcat(allow, id);
    }

    if (!ui->allow_count) strcat(allow, "only what the PS4 accepts by itself");
    draw_text(p, &font_text, 80, y + 20, MUTED, allow);
    draw_text(p, &font_text, 80, y + 60, MUTED, "In a game, pick the user who started it when the PS4 asks who is using the controller.");
}

/* Whether the PS4 accepts a built-in ID now. The payload borrows the two third-party entries. */
static int builtin_works(const Ui* ui, uint32_t id) {
    IdPlan plan;

    if (is_dualshock4(id) || !ui->status.running || plan_ids(ui->status.allow, ui->status.allow_count, &plan)) return 1;
    return id >> 16 == 0x044f ? !plan.a_vendor : !plan.b_vendor;
}

static void draw_devices(const Ui* ui, uint32_t* p) {
    const Status* s = &ui->status;
    char text[80];

    draw_text(p, &font_text, 80, 240, MUTED, "Bluetooth devices the PS4 has seen since AnyzBluetooth started.");

    if (!s->device_count) {
        draw_text(p, &font_bold, 80, 320, WHITE, s->running ? "Nothing seen yet" : "Start AnyzBluetooth first");
        draw_text(p, &font_text, 80, 372, MUTED, s->running && s->firmware != 0x10010001 ? "This list needs firmware 10.01. You can still add IDs by hand under Allowed."
                                                 : "Try to pair a controller in Settings > Devices > Bluetooth Devices, then come back here.");
        return;
    }

    int first = ui->row > 7 ? ui->row - 7 : 0;

    for (int i = first; i < (int)s->device_count && i < first + 8; ++i) {
        const Device* d = &s->devices[i];
        int allowed = allowed_at(ui, d->id) >= 0;

        for (int b = 0; b < BUILTINS; ++b)
            if (builtin[b].id == d->id) allowed |= builtin_works(ui, d->id);


        if (d->present)
            snprintf(text, sizeof(text), "%s   here now", d->address);
        else
            snprintf(text, sizeof(text), "%s   seen %u s ago", d->address, d->seconds_ago);
        device_row(p, 296 + (i - first) * 86, i == ui->row, d->id, id_name(d->id), text, allowed ? GREEN : RED, allowed ? "Allowed" : "Blocked");
    }
}

static void draw_enter_row(const Ui* ui, uint32_t* p, int y, int selected) {
    char text[16];

    panel(p, 80, y, 1760, 78, selected ? PANEL_ON : PANEL);
    if (selected) fill(p, 80, y + 14, 6, 50, BLUE);

    if (ui->editing) {
        id_text(text, sizeof(text), ui->edit_id);
        int at = ui->digit + (ui->digit > 3), w = font_mono.glyphs[0].advance;

        fill(p, 112 + at * w - 1, y + 12, w + 2, 54, BLUE);
        draw_text(p, &font_mono, 112, y + 20, WHITE, text);
        draw_text(p, &font_small, 400, y + 24, MUTED, "Up/Down change   Left/Right move   X allow or block   O cancel");
        return;
    }

    int x = draw_text(p, &font_text, 112, y + 20, WHITE, "Enter another ID...") + 60;

    for (unsigned i = 0; i < ui->allow_count; ++i) {
        int listed = 0;

        for (int k = 0; k < PRESETS; ++k) listed |= presets[k].id == ui->allow[i];
        if (listed) continue;
        id_text(text, sizeof(text), ui->allow[i]);
        x = draw_text(p, &font_mono, x, y + 20, GREEN, text) + 40;
    }
}

static void draw_allow(const Ui* ui, uint32_t* p) {
    char text[80];
    int first = ui->row - ROWS_SHOWN / 2;

    if (first > ALLOW_ROWS - ROWS_SHOWN) first = ALLOW_ROWS - ROWS_SHOWN;
    if (first < 0) first = 0;
    draw_text(p, &font_text, 80, 240, MUTED, "Controllers from two makers fit at once. The choice is remembered.");

    for (int row = first; row < first + ROWS_SHOWN; ++row) {
        int y = 296 + (row - first) * 84, selected = row == ui->row;

        if (row == ENTER_ROW)
            draw_enter_row(ui, p, y, selected);
        else if (row < PRESETS) {
            uint32_t id = presets[row].id;
            int on = allowed_at(ui, id) >= 0;

            device_row(p, y, selected, id, presets[row].name, id == 0x045e02fd ? "Tested" : id == 0x057e2006 ? "Connects" : "Not tested yet",
                       on ? GREEN : RED, on ? "Allowed" : "Blocked");
        } else {
            int b = row - ENTER_ROW - 1, works = builtin_works(ui, builtin[b].id);

            device_row(p, y, selected, builtin[b].id, builtin[b].name, "Built into the PS4", works ? GREEN : AMBER,
                       works ? "Allowed" : "Paused while running");
        }
    }

    snprintf(text, sizeof(text), "%d of %d   Up / Down for more", ui->row + 1, ALLOW_ROWS);
    draw_text(p, &font_small, 80, 900, MUTED, text);
}

static void stick(uint32_t* p, int x, int y, const char* name, uint8_t sx, uint8_t sy, int down) {
    panel(p, x, y, 220, 220, down ? PANEL_ON : PANEL);
    fill(p, x + 109, y + 10, 2, 200, LINE);
    fill(p, x + 10, y + 109, 200, 2, LINE);
    panel(p, x + 10 + sx * 168 / 255, y + 10 + sy * 168 / 255, 32, 32, BLUE);
    draw_text(p, &font_small, x, y + 232, MUTED, name);
}

static void trigger(uint32_t* p, int x, int y, const char* name, uint8_t value) {
    panel(p, x, y, 420, 40, PANEL);
    if (value) fill(p, x + 6, y + 6, value * 408 / 255, 28, BLUE);
    draw_text(p, &font_small, x + 440, y + 4, MUTED, name);
}

static void draw_test(const Ui* ui, uint32_t* p) {
    static const struct {
        uint32_t key;
        const char* name;
    } keys[] = {{KEY_CROSS, "Cross"}, {KEY_CIRCLE, "Circle"}, {KEY_SQUARE, "Square"}, {KEY_TRIANGLE, "Triangle"},
                {KEY_L1, "L1"}, {KEY_R1, "R1"}, {KEY_L2, "L2"}, {KEY_R2, "R2"}, {KEY_UP, "Up"}, {KEY_DOWN, "Down"},
                {KEY_LEFT, "Left"}, {KEY_RIGHT, "Right"}, {KEY_L3, "L3"}, {KEY_R3, "R3"}, {KEY_OPTIONS, "Options"}, {KEY_TOUCH, "Touchpad"}};
    const PadState* pad = &ui->pad;

    draw_text(p, &font_text, 80, 240, MUTED, "Shows the controller signed in to your user. L1 and R1 also change tabs.");

    for (int i = 0; i < 16; ++i) {
        int x = 80 + i % 4 * 220, y = 310 + i / 4 * 92, on = (pad->buttons & keys[i].key) != 0;

        panel(p, x, y, 204, 76, on ? BLUE : PANEL);
        draw_text(p, &font_text, x + (204 - text_width(&font_text, keys[i].name)) / 2, y + 18, on ? RGB(10, 14, 26) : WHITE, keys[i].name);
    }

    stick(p, 1060, 310, "Left stick", pad->lx, pad->ly, (pad->buttons & KEY_L3) != 0);
    stick(p, 1340, 310, "Right stick", pad->rx, pad->ry, (pad->buttons & KEY_R3) != 0);
    trigger(p, 1060, 600, "L2", pad->l2);
    trigger(p, 1060, 656, "R2", pad->r2);

    for (unsigned i = 0, y = 740; i < ui->status.controller_count; ++i) {
        const Controller* c = &ui->status.controllers[i];
        char text[160];

        if (!c->unknown[0]) continue;
        snprintf(text, sizeof(text), "%04x:%04x sent data this version cannot read:", c->id >> 16, c->id & 0xffff);
        draw_text(p, &font_text, 80, (int)y, AMBER, text);
        draw_text(p, &font_small, 80, (int)y + 44, MUTED, c->unknown);
        y += 92;
    }
}

void ui_draw(const Ui* ui, uint32_t* p) {
    static const char* const tabs[TAB_COUNT] = {"Home", "Devices", "Allowed", "Test"};
    int x = 80;

    fill(p, 0, 0, SCREEN_W, SCREEN_H, BACKGROUND);
    x = draw_text(p, &font_title, x, 52, WHITE, "AnyzBluetooth");
    draw_text(p, &font_text, x + 22, 78, MUTED, "by Z330");
    x = 80;

    for (int i = 0; i < TAB_COUNT; ++i) {
        int on = i == (int)ui->tab;

        draw_text(p, &font_bold, x, 154, on ? WHITE : MUTED, tabs[i]);
        int w = text_width(&font_bold, tabs[i]);

        if (on) fill(p, x, 202, w, 5, BLUE);
        x += w + 60;
    }

    fill(p, 80, 207, 1760, 2, LINE);
    if (ui->tab == TAB_HOME) draw_home(ui, p);
    if (ui->tab == TAB_DEVICES) draw_devices(ui, p);
    if (ui->tab == TAB_ALLOW) draw_allow(ui, p);
    if (ui->tab == TAB_TEST) draw_test(ui, p);
    if (ui->message[0]) draw_text(p, &font_text, 80, 958, ui->message_is_error ? RED : GREEN, ui->message);
    draw_text(p, &font_small, 80, 1014, MUTED, ui->tab == TAB_TEST ? "L1 / R1  change tab" : "L1 / R1  change tab      Up / Down  choose      X  select");
    const char* credit = "Inspired by DualSense-PS4 by Diramix";
    draw_text(p, &font_small, 1840 - text_width(&font_small, credit), 1014, MUTED, credit);
}
