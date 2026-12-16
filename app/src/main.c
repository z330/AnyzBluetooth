#include <fcntl.h>
#include <stddef.h>
#include <orbis/Net.h>
#include <orbis/Pad.h>
#include <orbis/SystemService.h>
#include <orbis/UserService.h>
#include <orbis/VideoOut.h>
#include <orbis/libkernel.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <unistd.h>
#include "../../payload/src/anyzbt.h"
#include "ui.h"

#define PAYLOAD "/app0/assets/payload.bin"
#define LOADER_PORT 9090
#define USERS 4
#define START_LIMIT 12 /* Seconds. */

/* ---- Files ---- */

static int read_file(const char* path, char* out, size_t size) {
    int fd = open(path, O_RDONLY);

    if (fd < 0) return -1;
    size_t used = 0;

    for (ssize_t got; used < size && (got = read(fd, out + used, size - used)) > 0;) used += (size_t)got;
    close(fd);

    return (int)used;
}

static int write_file(const char* path, const char* text) {
    int fd = open(path, O_WRONLY | O_CREAT | O_TRUNC, 0666);

    if (fd < 0) return -1;
    ssize_t size = (ssize_t)strlen(text), wrote = write(fd, text, (size_t)size);

    close(fd);

    return wrote == size ? 0 : -1;
}

static long wall_seconds(void) {
    struct timeval time;

    return gettimeofday(&time, 0) ? 0 : (long)time.tv_sec;
}

static void refresh_status(Status* status) {
    static char text[4096];
    int size = read_file(ANYZBT_STATUS, text, sizeof(text) - 1);

    text[size > 0 ? size : 0] = 0;
    status_parse(text, status);
    long age = wall_seconds() - status->clock;

    /* The file outlives a crash or restart, so it only counts while it keeps being rewritten. */
    if (age < -5 || age > 5) {
        uint32_t firmware = status->firmware;

        memset(status, 0, sizeof(*status));
        status->firmware = firmware;
    }
}

static void load_allow(Ui* ui) {
    char text[512];
    int size = read_file(ANYZBT_ALLOW, text, sizeof(text) - 1);

    text[size > 0 ? size : 0] = 0;
    ui->allow_count = 0;
    if (!size) return; /* An empty file is a choice: nothing is allowed. */

    for (char* line = strtok(text, "\r\n"); line && ui->allow_count < MAX_ALLOW; line = strtok(0, "\r\n")) {
        unsigned vendor, product;

        if (sscanf(line, "%4x:%4x", &vendor, &product) == 2) ui->allow[ui->allow_count++] = vendor << 16 | product;
    }

    IdPlan plan;

    if (plan_ids(ui->allow, ui->allow_count, &plan)) ui->allow_count = 0;
    if (!ui->allow_count) ui->allow[ui->allow_count++] = ANYZBT_DEFAULT_ID;
}

static void save_allow(Ui* ui) {
    char text[16 * MAX_ALLOW] = "";

    for (unsigned i = 0; i < ui->allow_count; ++i)
        snprintf(text + strlen(text), sizeof(text) - strlen(text), "%04x:%04x\n", ui->allow[i] >> 16, ui->allow[i] & 0xffff);

    if (write_file(ANYZBT_ALLOW, text)) {
        ui_message(ui, 1, "Could not save to /data/anyzbt/allow.txt.");
        return;
    }

    if (ui->status.running) write_file(ANYZBT_RELOAD, "");
}

/* ---- Sandbox ---- */

/* Apps see a private file system. GoldHEN's command 2 gives this one the real /data, which it shares
 * with the payload. /app0 cannot be reached afterwards. Returns 0 if /data/anyzbt can be written. */
static int leave_sandbox(void) {
    static uint64_t backup[16]; /* GoldHEN saves the old identity here; it uses 72 bytes. */
    long rc = 500;

    __asm__ volatile("syscall; jnc 1f; neg %%rax; 1:" : "+a"(rc) : "D"(2L), "S"(backup) : "rcx", "rdx", "r8", "r9", "r10", "r11", "cc", "memory");
    mkdir(ANYZBT_DIR, 0777);
    char text[96];

    snprintf(text, sizeof(text), "version=" APP_VERSION "\nsandbox=%ld\n", rc);

    /* Only the result counts: some setups let apps write to /data without asking. */
    return write_file(ANYZBT_DIR "/app.txt", text);
}

/* ---- Payload ---- */

static char payload[1024 * 1024];
static int payload_size;

static void start_payload(Ui* ui) {
    int size = payload_size;

    if (size <= 0) {
        ui_message(ui, 1, "The payload is missing from this app. Install the app again.");
        return;
    }

    unlink(ANYZBT_STOP);

    /* The plugin this replaces holds the same controller; ask it to leave first. */
    if (!access("/data/xbox_native.log", F_OK) && !write_file("/data/xbox_native.stop", "")) sceKernelUsleep(2000000);
    OrbisNetId s = sceNetSocket("anyzbt", ORBIS_NET_AF_INET, ORBIS_NET_SOCK_STREAM, 0);
    /* The toolchain has no IPv4 address type, so this is the FreeBSD layout. */
    struct {
        uint8_t length, family;
        uint16_t port;
        uint8_t ip[4], zero[8];
    } address = {16, ORBIS_NET_AF_INET, sceNetHtons(LOADER_PORT), {127, 0, 0, 1}, {0}};

    if (s < 0 || sceNetConnect(s, (OrbisNetSockaddr*)&address, sizeof(address)) < 0) {
        if (s >= 0) sceNetSocketClose(s);
        ui_message(ui, 1, "GoldHEN is not listening. Turn BinLoader Server off and on in GoldHEN, then try again.");
        return;
    }

    int sent = 0;

    while (sent < size) {
        int count = sceNetSend(s, payload + sent, (size_t)(size - sent), 0);

        if (count <= 0) break;
        sent += count;
    }

    sceNetSocketClose(s);
    ui_message(ui, sent < size, sent < size ? "Sending to GoldHEN was cut off. Try again." : "Sent to GoldHEN. Starting...");
}

/* ---- Screen ---- */

typedef struct {
    int video, current;
    uint32_t* buffers[2];
    OrbisKernelEqueue queue;
    int64_t frame;
} Screen;

static int screen_open(Screen* screen) {
    const size_t size = (SCREEN_W * SCREEN_H * 4 + 0x1fffff) & ~(size_t)0x1fffff;
    OrbisVideoOutBufferAttribute attribute;
    off_t offset = 0;
    void* memory = 0;

    memset(screen, 0, sizeof(*screen));
    screen->video = sceVideoOutOpen(ORBIS_VIDEO_USER_MAIN, ORBIS_VIDEO_OUT_BUS_MAIN, 0, 0);
    if (screen->video < 0 || sceKernelCreateEqueue(&screen->queue, "flip") < 0) return -1;
    sceVideoOutAddFlipEvent(screen->queue, screen->video, 0);
    if (sceKernelAllocateDirectMemory(0, sceKernelGetDirectMemorySize(), size * 2, 0x200000, 3, &offset) < 0 ||
        sceKernelMapDirectMemory(&memory, size * 2, 0x33, 0, offset, 0x200000) < 0) return -2;
    screen->buffers[0] = memory;
    screen->buffers[1] = (uint32_t*)((char*)memory + size);
    sceVideoOutSetBufferAttribute(&attribute, 0x80000000, 1, 0, SCREEN_W, SCREEN_H, SCREEN_W);
    if (sceVideoOutRegisterBuffers(screen->video, 0, (void**)screen->buffers, 2, &attribute)) return -3;
    sceVideoOutSetFlipRate(screen->video, 0);

    return 0;
}

static void screen_show(Screen* screen, const uint32_t* pixels) {
    memcpy(screen->buffers[screen->current], pixels, SCREEN_W * SCREEN_H * 4);
    ++screen->frame;
    sceVideoOutSubmitFlip(screen->video, screen->current, ORBIS_VIDEO_OUT_FLIP_VSYNC, screen->frame);

    for (int tries = 0; tries < 10; ++tries) {
        OrbisVideoOutFlipStatus status;
        OrbisKernelEvent event;
        OrbisKernelUseconds limit = 100000;
        int count = 0;

        sceVideoOutGetFlipStatus(screen->video, &status);
        if (status.flipArg >= screen->frame) break;
        sceKernelWaitEqueue(screen->queue, &event, 1, &count, &limit);
    }

    screen->current ^= 1;
}

/* ---- Controllers: every signed-in user can drive the app ---- */

typedef struct {
    int32_t user, handle;
} OpenPad;

static void open_pads(OpenPad* pads) {
    OrbisUserServiceLoginUserIdList list;

    if (sceUserServiceGetLoginUserIdList(&list) < 0) return;

    for (int i = 0; i < USERS; ++i) {
        if (list.userId[i] == pads[i].user && pads[i].handle >= 0) continue;
        if (pads[i].handle >= 0) scePadClose(pads[i].handle);
        pads[i].user = list.userId[i];
        pads[i].handle = pads[i].user >= 0 ? scePadOpen(pads[i].user, 0, 0, 0) : -1;
    }
}

static void read_pads(const OpenPad* pads, PadState* out) {
    PadState best = {.lx = 128, .ly = 128, .rx = 128, .ry = 128};
    uint32_t buttons = 0;

    for (int i = 0; i < USERS; ++i) {
        OrbisPadData data;

        memset(&data, 0, sizeof(data));
        if (pads[i].handle < 0 || scePadReadState(pads[i].handle, &data) < 0 || !data.connected) continue;
        /* The top bit means the system has taken the controller, for example for its quick menu. */
        if (data.buttons & 0x80000000u) continue;
        int busy = data.buttons || data.leftStick.x < 100 || data.leftStick.x > 156 || data.leftStick.y < 100 ||
                   data.leftStick.y > 156 || data.rightStick.x < 100 || data.rightStick.x > 156 || data.rightStick.y < 100 ||
                   data.rightStick.y > 156;

        buttons |= data.buttons;
        if (best.connected && !busy) continue;
        best = (PadState){0, data.leftStick.x, data.leftStick.y, data.rightStick.x, data.rightStick.y,
                          data.analogButtons.l2, data.analogButtons.r2, 1};
    }

    best.buttons = buttons;
    *out = best;
}

int main(void) {
    static uint32_t pixels[SCREEN_W * SCREEN_H];
    static Ui ui, shown;
    Screen screen;
    OpenPad pads[USERS];
    uint32_t held = 0xffffffffu; /* Ignores whatever was pressed to launch the app. */

    payload_size = read_file(PAYLOAD, payload, sizeof(payload));
    sceUserServiceInitialize(0);
    scePadInit();
    sceNetInit();
    for (int i = 0; i < USERS; ++i) pads[i] = (OpenPad){-1, -1};
    int rc = screen_open(&screen);
    int no_files = leave_sandbox();
    long started = 0;

    load_allow(&ui);
    refresh_status(&ui.status);

    sceSystemServiceHideSplashScreen();

    if (rc) {
        write_file(ANYZBT_DIR "/app_error.txt", "The app could not open the screen.\n");
        return 1;
    }

    for (unsigned tick = 0;; ++tick) {
        if (tick % 60 == 0) open_pads(pads);

        if (tick % 30 == 0) {
            int was = ui.status.running;

            refresh_status(&ui.status);
            if (!was && ui.status.running) ui_message(&ui, 0, "AnyzBluetooth started.");
            if (was && !ui.status.running) ui_message(&ui, 0, "AnyzBluetooth stopped.");
            if (ui.status.running) started = 0;

            if (started && wall_seconds() - started > START_LIMIT) {
                started = 0;
                ui_message(&ui, 1, "It did not start. Fully restart the PS4, turn GoldHEN back on, and try again.");
            }

            if (no_files) ui_message(&ui, 1, "GoldHEN did not give this app access to /data, so it cannot work. Is GoldHEN on?");
        }

        read_pads(pads, &ui.pad);
        uint32_t pressed = ui.pad.buttons & ~held;

        held = ui.pad.buttons;
        Action action = ui_input(&ui, pressed);

        if (action == ACTION_START && !no_files) {
            start_payload(&ui);
            started = ui.message_is_error ? 0 : wall_seconds();
        }

        if (action == ACTION_STOP) ui_message(&ui, write_file(ANYZBT_STOP, "") != 0, "Stopping...");
        if (action == ACTION_SAVE) save_allow(&ui);

        if (action == ACTION_RECORD) {
            if (ui.status.recording) {
                unlink(ANYZBT_RECORD);
                ui_message(&ui, 0, "Saved in /data/anyzbt/recording.txt. Copy it off the PS4 by FTP.");
            } else
                ui_message(&ui, write_file(ANYZBT_RECORD, "") != 0,
                           "Press each button once, in order, then move each stick. Then stop recording.");
        }

        if (tick < 2 || memcmp(&ui, &shown, sizeof(ui))) {
            ui_draw(&ui, pixels);
            screen_show(&screen, pixels);
            shown = ui;
        } else
            sceKernelUsleep(16000);
    }
}
