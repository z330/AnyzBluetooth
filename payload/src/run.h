/* Included by main.c. */

#define MAX_LINKS 15
#define MAX_SEEN 16
#define MAX_PADS 4

/* ---- Kernel side ---- */

struct EditRequest {
    u32 count, restore, applied;
    IdPlan plan;
    int detail;
    struct Edit edits[MAX_EDITS];
};
struct EditArgs {
    void* function;

    struct EditRequest* request;
};

static u64 kernel_base(void) {
    u32 low, high;

    __asm__ volatile("rdmsr" : "=a"(low), "=d"(high) : "c"(0xC0000082));
    u64 base = (((u64)high << 32) | low) - 0x1C0;

    return (base >> 48) != 0xFFFF || (base & 0x3FFF) ? 0 : base;
}

/* Changes the built-in checks, or puts them back. Writes nothing unless every value is as expected. */
static int edit_allowlist(void* thread, struct EditArgs* args) {
    (void)thread;
    u64 base = kernel_base();

    struct EditRequest* r = args->request;
    if (!base || !r) return 22;

    if (!r->restore) {
        r->detail = plan_edits(base, &r->plan, r->edits);
        if (r->detail <= 0) return 45;
        r->count = (u32)r->detail;
    } else if (!r->applied)
        return 0;

    for (u32 i = 0; i < r->count; ++i) {
        u64 expected = r->restore ? r->edits[i].replacement : r->edits[i].original;

        if (peek(base + r->edits[i].offset, r->edits[i].size) != expected) {
            r->detail = 0x1000 + (int)i;
            return 22;
        }
    }

    u64 flags, cr0;

    __asm__ volatile("pushfq; popq %0; cli; mov %%cr0, %1" : "=r"(flags), "=r"(cr0)::"memory");
    u64 writable = cr0 & ~(1UL << 16);

    __asm__ volatile("mov %0, %%cr0" ::"r"(writable) : "memory");
    for (u32 i = 0; i < r->count; ++i)
        poke(base + r->edits[i].offset, r->edits[i].size, r->restore ? r->edits[i].original : r->edits[i].replacement);
    __asm__ volatile("mov %0, %%cr0; pushq %1; popfq" ::"r"(cr0), "r"(flags) : "memory", "cc");
    r->applied = !r->restore;

    return 0;
}

struct Link {
    u64 address;
    u32 flags, id, type;
};
struct LinkRequest {
    u32 count;
    struct Link links[MAX_LINKS];
};
struct LinkArgs {
    void* function;

    struct LinkRequest* request;
};

/* Copies the Bluetooth link table under its own lock. Offsets are for firmware 10.01 only. */
static int read_links(void* thread, struct LinkArgs* args) {
    (void)thread;
    u64 base = kernel_base();

    struct LinkRequest* r = args->request;
    if (!base || !r) return 22;
    /* Both functions start "push rbp; mov rbp, rsp". */
    if ((*(u32*)(base + 0x5bfdc0) != 0xe5894855) || (*(u32*)(base + 0x5bfe40) != 0xe5894855)) return 45;
    int (*lock)(void) = (void*)(base + 0x5bfdc0);
    int (*unlock)(int) = (void*)(base + 0x5bfe40);
    int rc = lock();

    if (rc) return rc;
    const u8* context = *(u8**)(base + 0x2611010);
    u32 count = 0;

    if (context && ((u64)context >> 48) == 0xffff) {
        for (u32 i = 0; i < MAX_LINKS; ++i) {
            const u8* link = context + 0x42a8 + i * 0x1588;
            const u8* device = *(u8**)(link + 0x638);
            u64 address = *(u64*)(link + 0x30);

            if (!address || !device || ((u64)device >> 48) != 0xffff) continue;
            r->links[count].address = address;
            r->links[count].flags = *(u32*)(link + 0x18);
            r->links[count].id = (u32) * (u16*)(device + 0x28) << 16 | *(u16*)(device + 0x2a);
            r->links[count].type = device[0x2f];
            ++count;
        }
    }

    r->count = count;
    unlock(0);

    return 0;
}

/* ---- Status file ---- */

struct Text {
    char data[3072];
    u32 length;
};

static void put(struct Text* out, const char* text) {
    while (*text && out->length < sizeof(out->data)) out->data[out->length++] = *text++;
}

static void put_hex(struct Text* out, u64 value, unsigned digits) {
    while (digits--) {
        char c[2] = {"0123456789abcdef"[(value >> (digits * 4)) & 15], 0};

        put(out, c);
    }
}

static void put_number(struct Text* out, u64 value) {
    char digits[24];
    unsigned at = sizeof(digits);

    digits[--at] = 0;
    do {
        digits[--at] = (char)('0' + value % 10);
        value /= 10;
    } while (value);
    put(out, digits + at);
}

static void put_id(struct Text* out, u32 id) {
    put_hex(out, id >> 16, 4);
    put(out, ":");
    put_hex(out, id & 0xffff, 4);
}

struct Seen {
    u64 address, last;
    u32 id;
    int present;
};

struct Pad {
    u64 address;
    u32 id;
    struct VirtualPad device;
    PadSample sample;
    DualSenseState state;
    int connected;
    u64 last_input, link_event, last_output, reports, rejected, inserted, failed;
    u8 large, small;
    u8 unknown[80];
    u32 unknown_length;
    PadMemory memory;
    u64 last_command;
    u8 commands;
    struct Pad* partner; /* The other Joy-Con, when both act as one controller. */
};

static void write_status(const struct Text* text) {
    long fd = call3(5, (long)ANYZBT_DIR "/status.tmp", 0x601, 0666);

    if (fd < 0) return;
    call3(4, fd, (long)text->data, text->length);
    call3(6, fd, 0, 0);
    call3(128, (long)ANYZBT_DIR "/status.tmp", (long)ANYZBT_STATUS, 0);
}

static void describe(struct Text* out, const char* state, u32 firmware, const u32* ids, u32 id_count,
                     const struct Pad* pads, const struct Seen* seen, u64 time) {
    out->length = 0;
    put(out, "state=");
    put(out, state);
    put(out, "\nversion=" ANYZBT_VERSION "\nfirmware=");
    put_hex(out, firmware, 8);
    put(out, "\nclock=");
    put_number(out, (u64)wall_seconds());

    for (u32 i = 0; i < id_count; ++i) {
        put(out, "\nallow=");
        put_id(out, ids[i]);
    }

    /* pad=id connected buttons reports rejected */
    for (u32 i = 0; pads && i < MAX_PADS; ++i) {
        if (!pads[i].address) continue;
        put(out, "\npad=");
        put_id(out, pads[i].id);
        put(out, pads[i].connected ? " 1 " : " 0 ");
        put_hex(out, pads[i].sample.buttons, 8);
        put(out, " ");
        put_number(out, pads[i].reports);
        put(out, " ");
        put_number(out, pads[i].rejected);
        put(out, pads[i].partner ? " joined" : "");
        if (!pads[i].unknown_length) continue;
        put(out, "\nunknown=");
        put_id(out, pads[i].id);
        put(out, " ");
        for (u32 b = 0; b < pads[i].unknown_length; ++b) put_hex(out, pads[i].unknown[b], 2);
    }

    /* device=id address present seconds-ago */
    for (u32 i = 0; seen && i < MAX_SEEN; ++i) {
        if (!seen[i].address) continue;
        put(out, "\ndevice=");
        put_id(out, seen[i].id);
        put(out, " ");
        put_hex(out, seen[i].address, 12);
        put(out, seen[i].present ? " 1 " : " 0 ");
        put_number(out, (time - seen[i].last) / 1000000);
    }

    put(out, "\n");
}

static void note_links(struct Seen* seen, const struct LinkRequest* links, u64 time, long log) {
    for (u32 i = 0; i < MAX_SEEN; ++i) seen[i].present = 0;

    for (u32 l = 0; l < links->count; ++l) {
        const struct Link* link = &links->links[l];

        struct Seen* slot = 0;

        /* The ID is zero until the pad has told the console what it is. */
        if (!link->id) continue;
        for (u32 i = 0; i < MAX_SEEN && !slot; ++i)
            if (seen[i].address == link->address) slot = &seen[i];

        if (!slot) {
            slot = &seen[0];
            for (u32 i = 0; i < MAX_SEEN; ++i)
                if (!seen[i].address || seen[i].last < slot->last) {
                    slot = &seen[i];
                    if (!slot->address) break;
                }
            record(log, "device_seen", (long)link->id);
            slot->address = link->address;
        }

        slot->id = link->id;
        slot->last = time;
        slot->present = 1;
    }
}

/* ---- Pads ---- */

static void pad_neutral(struct Pad* pad) {
    pad->state = (DualSenseState){.left_x = 128, .left_y = 128, .right_x = 128, .right_y = 128};
    sample_neutral(&pad->sample);
    pad->large = pad->small = 0;
    memset(&pad->memory, 0, sizeof(pad->memory));
    pad->commands = 0;
}

static struct Pad* pad_for(struct Pad* pads, u64 address, u32 id) {
    struct Pad* free = 0;

    if (!address) return 0;
    for (u32 i = 0; i < MAX_PADS; ++i) {
        if (pads[i].address == address) {
            if (id) pads[i].id = id;
            return &pads[i];
        }

        /* An unused slot is best; failing that, one whose pad has gone. */
        if (!pads[i].connected && pads[i].device.handle < 0 && (!free || (free->address && !pads[i].address))) free = &pads[i];
    }

    if (!free || !id) return 0;
    struct VirtualPad device = free->device;

    memset(free, 0, sizeof(*free));
    free->device = device;
    free->address = address;
    free->id = id;
    free->sample.orientation[3] = 1.0f;
    free->sample.acceleration[1] = 1.0f;
    free->sample.connected = 1;
    pad_neutral(free);

    return free;
}

static void pad_report(long log, struct Pad* pad, const u8* report, u32 length, u64 time) {
    /* Answers to commands repeat the buttons, so they decode like any other report. */
    if (decode_report(pad->id, report, length, &pad->memory, &pad->state)) {
        ++pad->rejected;
        pad->unknown_length = length < sizeof(pad->unknown) ? length : sizeof(pad->unknown);
        for (u32 i = 0; i < pad->unknown_length; ++i) pad->unknown[i] = report[i];
        return;
    }

    pad->last_input = time;
    ++pad->reports;

    if (!pad->connected) {
        pad->connected = 1;
        pad->device.retry_at = time;
        record(log, "pad_connected", (long)pad->id);
        notify("Controller connected!\nPress its home button and pick your user.");
    }
}

static void fill_sample(PadSample* sample, const DualSenseState* state) {
    sample->buttons = state->buttons;
    sample->lx = state->left_x;
    sample->ly = state->left_y;
    sample->rx = state->right_x;
    sample->ry = state->right_y;
    sample->l2 = state->l2;
    sample->r2 = state->r2;
}

/* Two Joy-Cons make one controller, shown through the left one. One alone is held sideways. */
static void pair_joycons(struct Pad* pads) {
    struct Pad *left = 0, *right = 0;

    for (u32 i = 0; i < MAX_PADS; ++i) {
        pads[i].partner = 0;
        if (pads[i].connected && pads[i].id == JOYCON_L && !left) left = &pads[i];
        if (pads[i].connected && pads[i].id == JOYCON_R && !right) right = &pads[i];
        pads[i].memory.alone = 1;
    }

    if (left && right) {
        left->partner = right;
        right->partner = left;
        left->memory.alone = right->memory.alone = 0;
    }
}

static void pad_samples(struct Pad* pads) {
    for (u32 i = 0; i < MAX_PADS; ++i) {
        DualSenseState joined;

        struct Pad* pad = &pads[i];
        if (pad->partner && pad->id == JOYCON_L) {
            join_joycons(&pad->state, &pad->partner->state, &joined);
            fill_sample(&pad->sample, &joined);
        } else
            fill_sample(&pad->sample, &pad->state);
    }
}

static int shows_own_pad(const struct Pad* pad) {
    return pad->connected && !(pad->partner && pad->id == JOYCON_R);
}

static long send_report(long fd, u64 address, const u8* data, u32 size) {
    struct {
        u64 address;
        const void* buffer;
        u64 size;
        u64 report_id;
    } request = {address, data, size, data[0]};

    return call3(54, fd, 0x80206232UL, (long)&request);
}

/* Nintendo pads start in a mode without analogue sticks, flashing their lights, until told otherwise. */
static void wake_nintendo(long log, long fd, struct Pad* pad, u64 time) {
    if (pad->id >> 16 != 0x057e || !pad->connected || pad->commands >= 24 || time - pad->last_command < 250000) return;
    int lights = pad->memory.full;

    /* Keep asking for full reports until they arrive, then set the lights twice and stop. */
    if (lights && pad->commands < 22) pad->commands = 22;
    u8 command[NINTENDO_COMMAND_SIZE];

    nintendo_command(command, pad->commands, lights ? 0x30 : 0x03, lights ? 0x01 : 0x30);
    long rc = send_report(fd, pad->address, command, sizeof(command));

    if (rc || !pad->commands || lights) record(log, lights ? "nintendo_lights" : "nintendo_full_mode", rc);
    pad->last_command = time;
    ++pad->commands;
}

static void pad_rumble(long log, long fd, struct Pad* pad, u64 time) {
    /* Only the Xbox rumble packet is known to be right. */
    if (pad->id >> 16 != 0x045e || !pad->connected || pad->device.handle < 0 || !pad->device.feedback ||
        time - pad->last_output < 20000) return;
    u8 feedback[256] = {0};

    pad->device.feedback(pad->device.handle, feedback);
    u8 large = feedback[3], small = feedback[4];

    /* Each packet runs the motors for about 2.5 s, so steady rumble is renewed every second. */
    if (large == pad->large && small == pad->small &&
        (!(large || small) || time - pad->last_output < 1000000)) return;
    long rc = send_rumble(fd, pad->address, large, small);

    if (!rc) {
        pad->large = large;
        pad->small = small;
    } else if ((u32)rc != 0x802f3707u)
        record(log, "rumble_error", rc);
    pad->last_output = time;
}

/* ---- Recording, for adding support for new pads ---- */

struct Recording {
    long file;
    u64 written, reports;
    struct Text text;
    struct {
        u32 length;
        u8 data[80];
    } last[MAX_PADS];
};

static u64 wall_milliseconds(void) {
    struct {
        long seconds, microseconds;
    } time = {0, 0};

    return call3(116, (long)&time, 0, 0) ? 0 : (u64)time.seconds * 1000 + (u64)time.microseconds / 1000;
}

static void recording_flush(struct Recording* r) {
    if (r->file >= 0 && r->text.length) call3(4, r->file, (long)r->text.data, r->text.length);
    r->written += r->text.length;
    r->text.length = 0;
}

static void recording_start(struct Recording* r, u32 firmware, const struct Pad* pads) {
    r->written = r->reports = 0;
    memset(r->last, 0, sizeof(r->last));
    r->text.length = 0;
    r->file = call3(5, (long)ANYZBT_RECORDING, 0x209, 0666);
    put(&r->text, "# AnyzBluetooth " ANYZBT_VERSION " recording, firmware ");
    put_hex(&r->text, firmware, 8);
    put(&r->text, "\n# milliseconds id link report\n");
    for (u32 i = 0; i < MAX_PADS; ++i)
        if (pads[i].address) {
            put(&r->text, "# pad ");
            put_id(&r->text, pads[i].id);
            put(&r->text, "\n");
        }
    recording_flush(r);
}

static void recording_stop(struct Recording* r) {
    recording_flush(r);
    if (r->file >= 0) call3(6, r->file, 0, 0);
    r->file = -1;
}

/* Writes a report unless the same pad just sent the same one. Device addresses are left out. */
static void recording_add(struct Recording* r, u32 slot, u32 id, const u8* data, u32 length) {
    if (r->file < 0 || r->written > 4 * 1024 * 1024) return;
    int same = r->last[slot].length == length;

    for (u32 i = 0; same && i < length; ++i) same = r->last[slot].data[i] == data[i];
    if (same) return;
    r->last[slot].length = length;
    for (u32 i = 0; i < length; ++i) r->last[slot].data[i] = data[i];
    if (r->text.length + 2 * length + 64 > sizeof(r->text.data)) recording_flush(r);
    put_number(&r->text, wall_milliseconds());
    put(&r->text, " ");
    put_id(&r->text, id);
    put(&r->text, " ");
    put_number(&r->text, slot);
    put(&r->text, " ");
    for (u32 i = 0; i < length; ++i) put_hex(&r->text, data[i], 2);
    put(&r->text, "\n");
    ++r->reports;
}

/* ---- Main loop ---- */

static u32 load_ids(long log, u32* ids, IdPlan* plan) {
    char text[512];
    long fd = call3(5, (long)ANYZBT_ALLOW, 0, 0);
    long length = fd >= 0 ? call3(3, fd, (long)text, sizeof(text)) : 0;

    if (fd >= 0) call3(6, fd, 0, 0);
    u32 count = length > 0 ? parse_ids(text, (u64)length, ids, MAX_IDS) : 0;

    /* An empty file is a choice: nothing is allowed. A missing one means the default. */
    if (length >= 0 && fd >= 0 && !count) return 0;
    int rc = plan_ids(ids, count, plan);

    if (!rc) return count;
    if (length > 0) record(log, "allow_file_not_usable", rc);
    ids[0] = ANYZBT_DEFAULT_ID;
    plan_ids(ids, 1, plan);

    return 1;
}

static int exists(const char* path) {
    long fd = call3(5, (long)path, 0, 0);

    if (fd < 0) return 0;
    call3(6, fd, 0, 0);

    return 1;
}

static int native_run(void) {
    call3(136, (long)ANYZBT_DIR, 0777, 0);
    call3(10, (long)ANYZBT_RELOAD, 0, 0);
    long log = call3(5, (long)ANYZBT_LOG, 0x601, 0666);

    if (log < 0) return 1;
    int (*version)(void*) = 0;
    int (*sleep_us)(u32) = 0;
    u64 (*now)(void) = 0;

    struct {
        u64 size;
        char text[28];
        u32 version;
    } info = {.size = 40};

    if (call3(591, 0x2001, (long)"sceKernelGetSystemSwVersion", (long)&version) || !version || version(&info) ||
        call3(591, 0x2001, (long)"sceKernelUsleep", (long)&sleep_us) || !sleep_us ||
        call3(591, 0x2001, (long)"sceKernelGetProcessTime", (long)&now) || !now) {
        record(log, "missing_system_function", 1);
        call3(6, log, 0, 0);

        return 2;
    }

    record(log, "firmware", info.version);
    struct EditRequest edit = {0};
    struct Pad pads[MAX_PADS];
    struct Seen seen[MAX_SEEN];
    struct Text text;

    memset(pads, 0, sizeof(pads));
    memset(seen, 0, sizeof(seen));
    for (u32 i = 0; i < MAX_PADS; ++i) pads[i].device.handle = -1;
    u32 ids[MAX_IDS], id_count = load_ids(log, ids, &edit.plan);
    struct Recording recording;

    memset(&recording, 0, sizeof(recording));
    recording.file = -1;
    for (u32 i = 0; i < id_count; ++i) record(log, "allow", ids[i]);
    int result = 0, registered = 0;
    long queue = -1, fd = call3(5, (long)"/dev/bt", 2, 0);

    if (fd < 0 || (queue = call3(362, 0, 0, 0)) < 0) {
        record(log, "open_bluetooth", fd);
        result = 5;
        goto done;
    }

    struct {
        u64 ident;
        short filter;
        u16 flags;
        u32 fflags;
        long data;
        void* udata;
    } change = {(u64)fd, -1, 1, 0, 0, 0}, event;
    u64 mask = 0x1ff000000UL;

    if (call6(363, queue, (long)&change, 1, 0, 0, 0) || call3(4, fd, (long)&mask, sizeof(mask)) != 8) {
        record(log, "watch_bluetooth", -1);
        result = 6;
        goto done;
    }

    long rc = id_count ? call3(11, (long)edit_allowlist, (long)&edit, 0) : 0;

    record(log, "edit_allowlist", rc);
    record(log, "edit_detail", edit.detail);
    if (rc) {
        result = 8;
        goto done;
    }

    for (u32 i = 0; i < id_count; ++i) {
        struct {
            u16 vendor, product;
        } device = {(u16)(ids[i] >> 16), (u16)ids[i]};

        rc = call3(54, fd, 0x8004622bUL, (long)&device);
        record(log, "register", rc);
        if (!rc) registered |= 1 << i;
    }

    if (id_count && !registered) {
        result = 8;
        goto done;
    }

    notify("AnyzBluetooth is ON\nby Z330 - grab any controller!");
    int can_list = info.version == 0x10010001;
    u64 last_tick = now(), last_status = 0, last_check = 0, last_links = 0;
    long last_wall = wall_seconds();

    for (;;) {
        u64 time = now();
        long wall = wall_seconds();

        if (resume_gap(last_tick, time, last_wall, wall)) {
            record(log, "resumed_after", time - last_tick);
            break;
        }

        last_tick = time;
        last_wall = wall;

        if (time - last_check >= 500000) {
            last_check = time;
            if (exists(ANYZBT_STOP) || exists(ANYZBT_RELOAD)) break;
            int wanted = exists(ANYZBT_RECORD);

            if (wanted && recording.file < 0) recording_start(&recording, info.version, pads);
            if (!wanted && recording.file >= 0) recording_stop(&recording);
        }

        if (can_list && time - last_links >= 20000) {
            struct LinkRequest links;

            /* Touches the memory first, so the kernel can write to it while holding its lock. */
            memset(&links, 0, sizeof(links));
            last_links = time;
            rc = call3(11, (long)read_links, (long)&links, 0);

            if (rc) {
                record(log, "read_links", rc);
                can_list = 0;
            } else
                note_links(seen, &links, time, log);
        }

        if (time - last_status >= 1000000) {
            last_status = time;
            describe(&text, "running", info.version, ids, id_count, pads, seen, time);
            if (recording.file >= 0) {
                put(&text, "recording=");
                put_number(&text, recording.reports);
                put(&text, "\n");
            }
            write_status(&text);
        }

        for (u32 i = 0; i < MAX_PADS; ++i) {
            struct Pad* pad = &pads[i];

            if (pad->connected && input_lost(time, pad->last_input, pad->link_event)) {
                pad->connected = 0;
                pad->device.retry_at = 0;
                record(log, "pad_disconnected", (long)pad->id);
                notify("Controller disconnected");
            }

            pad_rumble(log, fd, pad, time);
            wake_nintendo(log, fd, pad, time);
        }

        struct {
            long seconds;
            long nanoseconds;
        } timeout = {0, 4000000}; /* Wakes early when a report arrives. */
        long ready = call6(363, queue, 0, 0, (long)&event, 1, (long)&timeout);

        if (ready < 0) {
            record(log, "wait_error", ready);
            break;
        }

        u8 buffer[256];
        long count = ready ? call3(3, fd, (long)buffer, sizeof(buffer)) : 0;

        if (count < 0 && count != -35) {
            record(log, "read_error", count);
            break;
        }

        for (long pos = 0; pos + 16 <= count; pos += 16) {
            u8 type = buffer[pos];
            u64 address = 0;

            if (type < 0x18 || type > 0x20) continue;
            for (unsigned i = 0; i < 8; ++i) address |= (u64)buffer[pos + 8 + i] << (8 * i);
            u32 id = 0;

            /* Event 0x18 says which registered device has linked: product, then vendor. */
            if (type == 0x18)
                id = (u32)buffer[pos + 6] << 16 | (u32)buffer[pos + 7] << 24 | buffer[pos + 4] | (u32)buffer[pos + 5] << 8;
            struct Pad* pad = pad_for(pads, address, id);

            if (type == 0x18 || type == 0x19) {
                record(log, type == 0x18 ? "linked" : "unlinked", (long)id);

                if (pad) {
                    pad->link_event = now();
                    pad_neutral(pad);
                }
            }

            u8 report[80];

            memset(report, 0, sizeof(report));
            struct {
                u64 address;
                void* buffer;
                u64 capacity;
                u64 reserved;
            } request = {address, report, sizeof(report), 0};
            long length = call3(54, fd, 0x80206233UL, (long)&request);

            if (pad && length > 2 && length <= (long)sizeof(report) && report[0] + 2 == length) {
                recording_add(&recording, (u32)(pad - pads), pad->id, report + 2, (u32)length - 2);
                pad_report(log, pad, report + 2, (u32)length - 2, now());
            }
        }

        time = now();
        pair_joycons(pads);
        pad_samples(pads);
        for (u32 i = 0; i < MAX_PADS; ++i) {
            struct Pad* pad = &pads[i];

            if (!pad->address) continue;
            pad->sample.timestamp = time;
            ++pad->sample.count;
            virtual_update(log, &pad->device, &pad->sample, time, sleep_us, &pad->inserted, &pad->failed, shows_own_pad(pad));
        }

        if (ready && count <= 0) sleep_us(1000);
    }

done:
    recording_stop(&recording);
    for (u32 i = 0; i < MAX_PADS; ++i) {
        if (pads[i].connected && pads[i].id >> 16 == 0x045e) send_rumble(fd, pads[i].address, 0, 0);
        if (pads[i].device.handle >= 0) record(log, "remove_virtual_pad", pads[i].device.remove(pads[i].device.handle));
    }

    for (u32 i = 0; i < id_count; ++i) {
        struct {
            u16 vendor, product;
        } device = {(u16)(ids[i] >> 16), (u16)ids[i]};

        if (registered & 1 << i) record(log, "unregister", call3(54, fd, 0x8004622cUL, (long)&device));
    }

    edit.restore = 1;
    if (edit.applied) record(log, "restore_allowlist", call3(11, (long)edit_allowlist, (long)&edit, 0));
    describe(&text, result ? "failed" : "stopped", info.version, ids, id_count, 0, 0, 0);
    write_status(&text);
    if (queue >= 0) call3(6, queue, 0, 0);
    if (fd >= 0) call3(6, fd, 0, 0);
    record(log, "finished", result);
    call3(6, log, 0, 0);

    return result;
}
