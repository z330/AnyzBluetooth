from common import run

run(r'''
#include "decode.h"
static int hex(const char* t, u8* out) { int n = 0; unsigned v; while (sscanf(t, "%2x", &v) == 1) { out[n++] = (u8)v; t += 2; } return n; }
static DualSenseState s;
static int decode(u32 id, const char* t) { u8 b[80]; int n = hex(t, b); return decode_report(id, b, (size_t)n, &s); }
int main(void) {
    const u32 xbox = 0x045e02fd, pro = 0x057e2009;
    /* Recorded from a real Xbox One S pad. */
    struct { const char* t; u32 b; } seen[] = {
        {"0100800080008000800000000000010000", 0x4000}, {"0100800080008000800000000000020000", 0x2000},
        {"0100800080008000800000000000080000", 0x8000}, {"0100800080008000800000000000100000", 0x1000},
        {"0100800080008000800000000000400000", 0x400}, {"0100800080008000800000000000800000", 0x800},
        {"0100800080008000800000000000000800", 8}, {"0100800080008000800000000000000001", 0x100000},
        {"010080008000800080ff03000000000000", 0x100}, {"0100800080008000800000ff0300000000", 0x200},
        {"0100800080008000800000000001000000", 0x10}, {"0100800080008000800000000003000000", 0x20},
        {"0100800080008000800000000005000000", 0x40}, {"0100800080008000800000000007000000", 0x80},
        {"0100800080008000800000000000000000", 0}};
    for (unsigned i = 0; i < sizeof(seen) / sizeof(*seen); ++i) assert(!decode(xbox, seen[i].t) && s.buttons == seen[i].b);
    assert(!decode(xbox, "0201") && s.buttons == 0x10000);
    assert(!decode(xbox, seen[0].t) && s.buttons == 0x14000);
    assert(!decode(xbox, "0200") && s.buttons == 0x4000);
    assert(decode(xbox, "0464") && s.buttons == 0x4000);
    /* Switch Pro, from its documented short report. */
    assert(!decode(pro, "3f0100080080008000800080") && s.buttons == 0x4000 && s.left_x == 128);
    assert(!decode(pro, "3f801002ffff008000800080") && s.buttons == (0x200 | 0x10000 | 0x20) && s.r2 == 255 && s.left_x == 255);
    assert(decode(pro, "3f0000090080008000800080"));
    /* Settings. */
    u32 ids[2];
    const char* t = "# pads\n045e:02fd\n  bad\n057E:2009 # pro\n1234:5678\n";
    assert(parse_ids(t, strlen(t), ids, 2) == 2 && ids[0] == xbox && ids[1] == pro && !check_ids(ids, 2));
    assert(parse_ids("045e:02fd", 9, ids, 2) == 1 && ids[0] == xbox);
    assert(parse_ids("045e:02fd1", 10, ids, 2) == 0 && parse_ids("45e:02fd", 8, ids, 2) == 0 && parse_ids("", 0, ids, 2) == 0);
    assert(check_ids((u32[]){0x045e02fd, 0x045e02e0}, 2) == -4);
    assert(check_ids((u32[]){0x054c09cc}, 1) == -3 && check_ids((u32[]){0x045e0000}, 1) == -2);
}''', 'decode.c', 'xbox.c', 'dualsense.c')
print('Controller decoding and settings passed')
