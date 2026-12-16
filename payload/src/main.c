
typedef __SIZE_TYPE__ NativeSize;
void* memset(void* pointer, int value, NativeSize length) {
    unsigned char* bytes = pointer;

    for (NativeSize i = 0; i < length; ++i) bytes[i] = (unsigned char)value;
    return pointer;
}
typedef unsigned long u64;
typedef unsigned int u32;
typedef unsigned short u16;
typedef unsigned char u8;

__attribute__((noinline)) static long call3(long number, long a, long b, long c) {
    long result;

    __asm__ volatile("syscall; jnc 1f; neg %%rax; 1:"
                     : "=a"(result), "+D"(a), "+S"(b), "+d"(c)
                     : "a"(number) : "rcx", "r8", "r9", "r10", "r11", "cc", "memory");
    return result;
}

__attribute__((noinline)) static long call6(long number, long a, long b, long c, long d, long e, long f) {
    register long r10 __asm__("r10") = d;
    register long r8 __asm__("r8") = e;
    register long r9 __asm__("r9") = f;
    long result;

    __asm__ volatile("syscall; jnc 1f; neg %%rax; 1:"
                     : "=a"(result), "+D"(a), "+S"(b), "+d"(c), "+r"(r10), "+r"(r8), "+r"(r9)
                     : "a"(number) : "rcx", "r11", "cc", "memory");
    return result;
}

static void record(long fd, const char* name, long value) {
    char line[96];
    u64 count = 0;

    while (*name && count < 60) line[count++] = *name++;
    line[count++] = '=';
    line[count++] = '0';
    line[count++] = 'x';
    for (int shift = 60; shift >= 0; shift -= 4)
        line[count++] = "0123456789abcdef"[((u64)value >> shift) & 15];
    line[count++] = '\n';
    call3(4, fd, (long)line, count);
}

/* Shows a message in the corner of the PS4 screen. */
static void notify(const char* text) {
    struct {
        int type, request, priority, message, target, user, unknown1, unknown2, application, error, unknown3;
        char use_icon;
        char text[1024], icon[1024], unknown[1024];
    } toast;
    _Static_assert(sizeof(toast) == 3120, "notification size");
    int (*send)(int, void*, u64, int) = 0;
    const char* icon = "cxml://psnotification/tex_icon_system";

    if (call3(591, 0x2001, (long)"sceKernelSendNotificationRequest", (long)&send) || !send) return;
    memset(&toast, 0, sizeof(toast));
    toast.target = -1;
    toast.use_icon = 1;
    for (unsigned i = 0; text[i] && i < sizeof(toast.text) - 1; ++i) toast.text[i] = text[i];
    for (unsigned i = 0; icon[i]; ++i) toast.icon[i] = icon[i];
    send(0, &toast, sizeof(toast), 0);
}

#include "anyzbt.h"
#include "decode.h"
#include "allowlist.h"

typedef struct {
    u32 buttons;
    u8 lx, ly, rx, ry, l2, r2;
    u16 padding;
    float orientation[4], acceleration[3], angular_velocity[3];
    u8 touch[24];
    u8 connected, alignment[3];
    u64 timestamp;
    u8 extension[16], count, unknown[15];
} PadSample;
_Static_assert(sizeof(PadSample) == 120, "PadSample size");
struct VirtualPad {
    int handle;
    int initialized;
    int (*add)(void*, int);

    unsigned failures;
    u64 retry_at;
    int (*insert)(int, const void*);
    int (*remove)(int);
    int (*feedback)(int, void*);
    int pending; /* Added, but its ID is not known yet. */
    unsigned known_count;
    u32 known[16]; /* Virtual pads that were there before ours. */
};
static const char* find_text(const char* text, const char* needle) {

    for (; *text; ++text) {
        unsigned i = 0;
        while (needle[i] && text[i] == needle[i]) ++i;
        if (!needle[i]) return text;
    }

    return 0;
}
/* Real pads are numbered up from 0x0300 and virtual ones down from 0x030d, so a real pad that
 * connects at the same moment is never taken for ours. */
static int is_virtual_device(u64 id) {
    return id && id < 0x80000000u && (id & 0xffff) >= 0x0308 && (id & 0xffff) <= 0x030d;
}

/* Finds virtual pads by asking the pad library which IDs take input. An ID is a counter above
 * 0x0308-0x030d. Returns the number found, or -1 if the library does not reject unknown IDs. */
static int find_virtual_devices(const struct VirtualPad* pad, u32* found, unsigned capacity) {
    PadSample neutral;

    memset(&neutral, 0, sizeof(neutral));
    neutral.lx = neutral.ly = neutral.rx = neutral.ry = 128;
    neutral.orientation[3] = 1.0f;
    neutral.connected = 1;
    if (!pad->insert(0x7ffe030d, &neutral)) return -1;
    unsigned count = 0;

    for (u32 slot = 0x030d; slot >= 0x0308; --slot)
        for (u32 generation = 0; generation < 0x400 && count < capacity; ++generation)
            if (!pad->insert((int)(generation << 16 | slot), &neutral)) found[count++] = generation << 16 | slot;
    return (int)count;
}

static int find_new_device(const struct VirtualPad* pad) {
    u32 found[16];
    int count = find_virtual_devices(pad, found, 16);

    for (int i = 0; i < count; ++i) {
        unsigned known = 0;

        while (known < pad->known_count && pad->known[known] != found[i]) ++known;
        if (known == pad->known_count) return (int)found[i];
    }

    return -1;
}

static int virtual_start(long log, struct VirtualPad* out, int (*sleep_us)(u32)) {
    int (*load)(const char*, u64, void*, u32, void*, int*) = 0;

    if (call3(591, 0x2001, (long)"sceKernelLoadStartModule", (long)&load) || !load) return -1;
    int module = 0;
    int (*add)(void*, int) = 0;

    if (!out->initialized) {
        int mbus = load("/system/common/lib/libSceMbus.sprx", 0, 0, 0, 0, 0);

        record(log, "load_mbus", mbus);
        module = load("/system/common/lib/libScePad.sprx", 0, 0, 0, 0, 0);
        record(log, "load_pad", module);
        if (module < 0) return -2;
        int (*init)(void) = 0, (*privilege)(int) = 0;

        if (call3(591, module, (long)"scePadInit", (long)&init) ||
            call3(591, module, (long)"scePadSetProcessPrivilege", (long)&privilege) ||
            call3(591, module, (long)"scePadVirtualDeviceAddDevice", (long)&add) ||
            call3(591, module, (long)"scePadVirtualDeviceInsertData", (long)&out->insert) ||
            call3(591, module, (long)"scePadVirtualDeviceDeleteDevice", (long)&out->remove)) return -3;
        if (!init || !privilege || !add || !out->insert || !out->remove) return -3;
        call3(591, module, (long)"scePadVirtualDeviceGetRemoteSetting", (long)&out->feedback);
        int rc = init();

        record(log, "pad_init", rc);
        if (rc) return -4;
        rc = privilege(1);
        record(log, "pad_privilege", rc);
        if (rc) return -5;
        out->add = add;
        out->initialized = 1;
    } else
        add = out->add;
    long fd = call3(5, (long)"/dev/klog", 4, 0);

    record(log, "open_klog", fd);
    int can_search = 0;

    if (!out->pending) {
        int known = find_virtual_devices(out, out->known, 16);

        record(log, "known_virtual_pads", known);
        can_search = known >= 0;
        out->known_count = known > 0 ? (unsigned)known : 0;
    } else
        can_search = find_virtual_devices(out, (u32[1]){0}, 1) >= 0;

    /* The kernel log has one reader at a time, so it may be busy; it is only a second source. */
    if (fd < 0 && !can_search) return -6;
    char buffer[2048];

    for (unsigned i = 0; fd >= 0 && i < 256; ++i) {
        long count = call3(3, fd, (long)buffer, sizeof(buffer));

        if (count <= 0) break;
    }

    struct {
        int size, user, reserved[6];
    } parameter = {32, 1, {0}};

    if (!out->pending) {
        record(log, "add_virtual_pad", add(&parameter, 3));
        out->pending = 1;
    }

    char line[1024];

    unsigned used = 0;

    for (unsigned tick = 0; tick < 500 && out->handle < 0; ++tick) {
        long count = fd >= 0 ? call3(3, fd, (long)buffer, sizeof(buffer)) : 0;

        if (can_search && tick % 20 == 19) out->handle = find_new_device(out);

        for (long i = 0; i < count && out->handle < 0; ++i) {
            char c = buffer[i];

            if (c == '\n') {
                line[used] = 0;

                if (find_text(line, "SCE_MBUS_EVENT_DEVICE_ADDED") && find_text(line, "[subType:2]")) {
                    const char* id = find_text(line, "DeviceId:0x");

                    if (id) {
                        id += 11;
                        u64 value = 0;

                        unsigned digits = 0;

                        while (*id && digits < 16) {
                            unsigned digit;
                            if (*id >= '0' && *id <= '9')
                                digit = (unsigned)(*id - '0');
                            else if (*id >= 'a' && *id <= 'f')
                                digit = (unsigned)(*id - 'a' + 10);
                            else if (*id >= 'A' && *id <= 'F')
                                digit = (unsigned)(*id - 'A' + 10);
                            else
                                break;
                            value = value * 16 + digit;
                            ++id;
                            ++digits;
                        }

                        if (digits && is_virtual_device(value)) out->handle = (int)value;
                    }
                }

                used = 0;
            } else if (used < sizeof(line) - 1)
                line[used++] = c;
            else
                used = 0;
        }

        if (out->handle < 0) sleep_us(10000);
    }

    if (fd >= 0) call3(6, fd, 0, 0);
    record(log, "virtual_handle", out->handle);
    if (out->handle >= 0) out->pending = 0;

    return out->handle < 0 ? -7 : 0;
}

static int resume_gap(u64 previous, u64 current, long previous_wall, long current_wall) {
    return current < previous || current - previous > 3000000 ||
           (previous_wall > 0 && current_wall > 0 &&
            (current_wall < previous_wall || current_wall - previous_wall > 3));
}

static long wall_seconds(void) {
    struct {
        long seconds, microseconds;
    } time = {0, 0};

    return call3(116, (long)&time, 0, 0) ? 0 : time.seconds;
}

static void virtual_reset(long log, struct VirtualPad* pad, u64 time) {

    if (pad->handle >= 0) {
        int rc = pad->remove(pad->handle);

        record(log, "retire_virtual", rc);
        if (rc) return;
    }

    pad->handle = -1;
    pad->failures = 0;
    pad->retry_at = time;
}

static void virtual_update(long log, struct VirtualPad* pad, const PadSample* sample, u64 time,
                           int (*sleep_us)(u32), u64* inserted, u64* failed, int connected) {

    if (!connected) {

        if (pad->handle >= 0 && time >= pad->retry_at) {
            virtual_reset(log, pad, time + 1000000);
            if (pad->handle >= 0) pad->retry_at = time + 1000000;
        }

        return;
    }

    if (pad->handle >= 0) {
        int rc = pad->insert(pad->handle, sample);

        if (!rc) {
            pad->failures = 0;
            ++*inserted;
            return;
        }

        ++*failed;
        if (!pad->failures) record(log, "insert_error", rc);
        if (++pad->failures < 3) return;
        virtual_reset(log, pad, time + 1000000);
    }

    if (time < pad->retry_at) return;
    pad->retry_at = time + 5000000;
    int rc = virtual_start(log, pad, sleep_us);

    record(log, "virtual_recovery", rc);
}

static long send_rumble(long fd, u64 address, u8 large, u8 small) {
    u8 output[XBOX_RUMBLE_SIZE];

    xbox_rumble_bluetooth(output, large, small);
    struct {
        u64 address;
        void* buffer;
        u64 size;
        u64 report_id;
    } request = {address, output, sizeof(output), output[0]};

    return call3(54, fd, 0x80206232UL, (long)&request);
}

static void sample_neutral(PadSample* sample) {
    sample->buttons = 0;
    sample->lx = sample->ly = sample->rx = sample->ry = 128;
    sample->l2 = sample->r2 = 0;
}

/* The pad is silent while nothing changes, so silence alone is not a disconnect. It switches
 * itself off after 15 idle minutes; a link event with no input after it means it has gone. */
static int input_lost(u64 current, u64 last_input, u64 link_event) {
    if (link_event > last_input && current - link_event > 3000000) return 1;
    return current > last_input && current - last_input > 960000000;
}

#include "run.h"

__attribute__((used)) static void* native_worker(void* guard) {
    int (*sleep_us)(u32) = 0;

    call3(591, 0x2001, (long)"sceKernelUsleep", (long)&sleep_us);
    int rc;

    for (;;) {
        rc = native_run();
        if (exists(ANYZBT_STOP)) {
            notify("AnyzBluetooth is off");
            break;
        }

        if (rc == 8) notify("AnyzBluetooth could not start.\nSee " ANYZBT_LOG);
        if (!sleep_us || rc == 2 || rc == 3 || rc == 4 || rc == 8) break;
        if (!exists(ANYZBT_RELOAD)) sleep_us(1000000);
    }

    call3(6, (long)guard, 0, 0);

    return (void*)(long)rc;
}

__attribute__((section(".text.entry"))) int _start(void) {
    long guard = call3(97, 2, 2, 0);

    if (guard < 0) return 1;
    struct {
        u8 length, family;
        u16 port;
        u32 address;
        u8 padding[8];
    } address = {
        16, 2, (37947 >> 8) | ((37947 & 255) << 8), 0x0100007f, {0}};

    if (call3(104, guard, (long)&address, sizeof(address)) < 0) {
        call3(6, guard, 0, 0);
        notify("AnyzBluetooth is already running");

        return 2;
    }

    void* (*map)(void*, u64, int, int, int, u64) = 0;
    int (*unmap)(void*, u64) = 0;
    int (*create)(void**, void*, void* (*)(void*), void*, const char*) = 0;
    int (*detach)(void*) = 0;

    if (call3(591, 0x2001, (long)"mmap", (long)&map) ||
        call3(591, 0x2001, (long)"munmap", (long)&unmap) ||
        call3(591, 0x2001, (long)"scePthreadCreate", (long)&create) ||
        call3(591, 0x2001, (long)"scePthreadDetach", (long)&detach) ||
        !map || !unmap || !create || !detach) {
        call3(6, guard, 0, 0);

        return 3;
    }

    const u8 *source, *end, *entry;

    __asm__ volatile("lea __image_start(%%rip),%0; lea __image_end(%%rip),%1; lea native_worker(%%rip),%2"
                     : "=r"(source), "=r"(end), "=r"(entry));
    u64 size = (u64)(end - source);

    if (!size || size > 1024 * 1024) {
        call3(6, guard, 0, 0);

        return 4;
    }

    u64 allocation = (size + 0x3fff) & ~0x3fffUL;
    u8* copy = map(0, allocation, 7, 0x1002, -1, 0);

    if (!copy || copy == (void*)-1) {
        call3(6, guard, 0, 0);

        return 5;
    }

    for (u64 i = 0; i < size; ++i) copy[i] = source[i];
    call3(10, (long)ANYZBT_STOP, 0, 0);
    void* thread = 0;
    void* (*worker)(void*) = (void*)(copy + (entry - source));
    int rc = create(&thread, 0, worker, (void*)guard, "AnyzBluetooth");

    if (rc) {
        unmap(copy, allocation);
        call3(6, guard, 0, 0);

        return rc;
    }

    detach(thread);

    return 0;
}
