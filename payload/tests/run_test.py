from common import root, run

main = (root / 'src/main.c').read_text()


def part(text, start, end):
    return text[text.index(start):text.index(end, text.index(start))]


loop = (root / 'src/run.h').read_text()
pads = part(main, 'typedef struct {\n    u32 buttons;', 'static const char* find_text')
pads += part(main, '/* Real pads are numbered', 'static int virtual_start(')
gaps = part(main, 'static int resume_gap(', 'static long wall_seconds(')
life = part(main, 'static void virtual_reset(', 'static long send_rumble(')
idle = part(main, 'static void sample_neutral(', '#include "run.h"')
run(r'''
#include "decode.h"
#include "anyzbt.h"
#include "allowlist.h"
static void record(long l, const char* n, long v) { (void)l; (void)n; (void)v; }
static void notify(const char* t) { (void)t; }
static long wall_seconds(void) { return 100; }
static long call3(long n, long a, long b, long c) { (void)n; (void)a; (void)b; (void)c; return 0; }
static long send_rumble(long fd, u64 a, u8 l, u8 s) { (void)fd; (void)a; (void)l; (void)s; return 0; }
''' + pads + r'''
static int starts, removed, insert_result;
static int remove_pad(int h) { (void)h; ++removed; return 0; }
static int insert(int id, const void* p) { (void)p; return id == 0x7ffe030d ? -1 : insert_result; }
static int virtual_start(long l, struct VirtualPad* p, int (*s)(u32)) { (void)l; (void)s; ++starts; p->handle = 0x11030d; return 0; }
''' + gaps + life + idle + part(loop, '#define MAX_LINKS', '/* ---- Kernel side')+ part(loop, 'struct Link {', 'struct LinkArgs {') + part(loop, '/* ---- Status file', '/* ---- Main loop') + r'''
int main(void) {
    assert(is_virtual_device(0xe030d) && is_virtual_device(0x17030c) && !is_virtual_device(0xf0300) && !is_virtual_device(0));
    assert(!resume_gap(1000, 11000, 100, 100) && resume_gap(1000, 4001001, 100, 100) && resume_gap(1000, 11000, 100, 160));
    assert(!input_lost(60000000, 1000000, 0) && input_lost(8000000, 1000000, 4000000) && !input_lost(60000000, 4000001, 4000000));

    struct Pad pads[MAX_PADS];
    memset(pads, 0, sizeof(pads));
    for (int i = 0; i < MAX_PADS; ++i) pads[i].device = (struct VirtualPad){.handle = -1, .insert = insert, .remove = remove_pad};
    u8 report[17] = {1, 0, 128, 0, 128, 0, 128, 0, 128, 0, 0, 0, 0, 0, 1, 0, 0};
    assert(!pad_for(pads, 0xaa, 0));                       /* input from a device nobody announced */
    struct Pad* a = pad_for(pads, 0xaa, 0x045e02fd);
    struct Pad* b = pad_for(pads, 0xbb, 0x057e2009);
    assert(a && b && a != b && pad_for(pads, 0xaa, 0) == a);
    pad_report(0, a, report, 17, 1000);
    pad_samples(pads);
    assert(a->connected && a->sample.buttons == 0x4000 && !b->connected && !b->sample.buttons);
    u64 in = 0, bad = 0;
    virtual_update(0, &a->device, &a->sample, 1000, 0, &in, &bad, 1);
    assert(starts == 1 && a->device.handle == 0x11030d);
    pad_report(0, b, report, 17, 1000);                    /* wrong layout for this pad */
    assert(b->rejected == 1 && b->unknown_length == 17 && !b->connected);

    /* Two Joy-Cons act as one pad, shown by the left one; alone, each is its own. */
    struct Pad* l = pad_for(pads, 0xc1, JOYCON_L);
    struct Pad* r = pad_for(pads, 0xc2, JOYCON_R);
    u8 full[12] = {0x30, 0, 0x8e, 0, 0, 2, 0, 8, 0x80, 0, 8, 0x80};
    pad_report(0, l, full, 12, 2000);
    pair_joycons(pads);
    assert(l->memory.alone && shows_own_pad(l) && !shows_own_pad(r));
    full[3] = 4; full[5] = 0;
    pad_report(0, r, full, 12, 2000);
    pair_joycons(pads);
    full[3] = 0; full[5] = 2;
    pad_report(0, l, full, 12, 2001);
    full[3] = 4; full[5] = 0;
    pad_report(0, r, full, 12, 2001);
    pad_samples(pads);
    assert(shows_own_pad(l) && !shows_own_pad(r) && l->sample.buttons == (0x10 | 0x4000));
    r->connected = 0;
    pair_joycons(pads);
    assert(shows_own_pad(l) && !l->partner && l->memory.alone);

    static struct Recording rec;
    rec.file = 5;
    recording_add(&rec, 0, 0x045e02fd, report, 17);
    recording_add(&rec, 0, 0x045e02fd, report, 17);
    recording_add(&rec, 1, 0x057e2006, full, 12);
    assert(rec.reports == 2);
    rec.text.data[rec.text.length] = 0;
    assert(strstr(rec.text.data, " 045e:02fd 0 0100800080") && strstr(rec.text.data, " 057e:2006 1 30008e04"));

    struct Seen seen[MAX_SEEN];
    memset(seen, 0, sizeof(seen));
    struct LinkRequest links = {2, {{0xaa, 0, 0x045e02fd, 2}, {0xdd, 0, 0, 2}}};
    note_links(seen, &links, 5000000, 0);
    links.count = 0;
    note_links(seen, &links, 6000000, 0);
    struct Text text;
    u32 ids[2] = {0x045e02fd, 0x057e2009};
    describe(&text, "running", 0x10010001, ids, 2, pads, seen, 8000000);
    text.data[text.length] = 0;
    assert(strstr(text.data, "state=running\n") && strstr(text.data, "firmware=10010001\n"));
    assert(strstr(text.data, "allow=045e:02fd\nallow=057e:2009\n"));
    assert(strstr(text.data, "pad=045e:02fd 1 00004000 1 0\n"));
    assert(strstr(text.data, "device=045e:02fd 0000000000aa 0 3\n") && !strstr(text.data, "0000000000dd"));
    assert(strstr(text.data, "unknown=057e:2009 0100800080"));
    for (u32 i = 0; i < MAX_SEEN + 4; ++i) { links = (struct LinkRequest){1, {{0x1000 + i, 0, 0xabcd1234, 2}}}; note_links(seen, &links, 9000000 + i, 0); }
    describe(&text, "running", 0x10010001, ids, 2, pads, seen, 9999999);
    assert(text.length < sizeof(text.data));
}''', 'decode.c', 'ids.c', 'xbox.c', 'dualsense.c')
print('Pad handling, device list and status file passed')
