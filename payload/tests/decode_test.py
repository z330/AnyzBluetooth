from common import run

run(r'''
#include "decode.h"
#include "ids.h"
static int hex(const char* t, u8* out) { int n = 0; unsigned v; while (sscanf(t, "%2x", &v) == 1) { out[n++] = (u8)v; t += 2; } return n; }
static DualSenseState s;
static PadMemory m;
static int decode(u32 id, const char* t) { u8 b[80]; int n = hex(t, b); return decode_report(id, b, (size_t)n, &m, &s); }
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
    /* Joy-Cons, full reports. Sticks: 0x800 is centre. */
    const u32 L = 0x057e2006, R = 0x057e2007;
    memset(&m, 0, sizeof(m));
    assert(!decode(L, "30008e000000000880000000") && m.full && s.left_x == 128 && s.left_y == 128 && !s.buttons);
    assert(!decode(L, "30008e000002000880000000") && s.buttons == 0x10);          /* up */
    assert(!decode(L, "30008e000080ffffff000000") && s.buttons == 0x100 && s.l2 == 255 && s.left_x == 255 && s.left_y == 0);
    DualSenseState left = s;
    assert(!decode(R, "30008e040200000000000880") && s.buttons == (0x4000 | 8));  /* B and plus */
    DualSenseState both;
    join_joycons(&left, &s, &both);
    assert(both.buttons == (0x100 | 0x4000 | 8) && both.left_x == 255 && both.right_x == 128 && both.l2 == 255 && !both.r2);
    m.alone = 1;
    assert(!decode(L, "30008e00000800f87f000000"));                               /* left button; stick pushed up */
    assert(s.buttons == 0x4000);
    memset(&m, 0, sizeof(m)); m.alone = 1;
    assert(!decode(L, "30008e000000000880000000") && !decode(L, "30008e0000000008ff000000") && s.left_x < 20 && s.left_y == 128);
    assert(!decode(L, "30008e000000ff0f80000000") && s.left_x == 128 && s.left_y < 20);   /* right becomes up */
    memset(&m, 0, sizeof(m)); m.alone = 1;
    assert(!decode(R, "30008e000000000000000880") && !decode(R, "30008e0800000000000008ff") && s.buttons == 0x4000 && s.left_x > 240);
    assert(!decode(R, "3f01000080008000800080") == 0);                            /* too short */
    assert(!decode(R, "3f0100020080008000800080") && s.buttons == 0x4000 && s.left_x == 255);
    u8 command[NINTENDO_COMMAND_SIZE];
    nintendo_command(command, 17, 3, 0x30);
    assert(command[0] == 1 && command[1] == 1 && command[10] == 3 && command[11] == 0x30);
    /* Settings. */
    u32 ids[MAX_IDS];
    IdPlan plan;
    const char* t = "# pads\n045e:02fd\n  bad\n057E:2007 # right\n057e:2006\n057e:2009\n045e:02e0\n";
    assert(parse_ids(t, strlen(t), ids, MAX_IDS) == 5 && !plan_ids(ids, 5, &plan));
    for (int i = 0; i < 5; ++i) assert(plan_accepts(&plan, ids[i]));
    assert(plan.a_vendor && plan.b_vendor && !plan_accepts(&plan, 0x054c09cc) && !plan_accepts(&plan, 0x057e1fff));
    assert(parse_ids("045e:02fd", 9, ids, 2) == 1 && ids[0] == xbox);
    assert(parse_ids("045e:02fd1", 10, ids, 2) == 0 && parse_ids("45e:02fd", 8, ids, 2) == 0 && parse_ids("", 0, ids, 2) == 0);
    assert(!plan_ids((u32[]){xbox}, 1, &plan) && plan.a_vendor && !plan.b_vendor && !plan_accepts(&plan, 0x045e02e0));
    assert(!plan_ids((u32[]){xbox, R, L}, 3, &plan) && !plan.a_family && plan.b_count == 2);
    assert(!plan_ids((u32[]){0x045e02fd, 0x045e02e0}, 2, &plan) && !plan.a_vendor && plan.b_count == 0x1e);
    assert(!plan_ids((u32[]){L, pro, 0x054c0ce6, 0x054c0c01}, 4, &plan) && plan.a_family && plan_accepts(&plan, 0x054c0ce6));
    assert(plan_ids((u32[]){L, xbox, 0x054c0ce6}, 3, &plan) == -4 && plan_ids((u32[]){xbox, 0x045e0b12}, 2, &plan) == -4);
    assert(plan_ids((u32[]){xbox, xbox}, 2, &plan) == -4 && plan_ids(ids, 0, &plan) == -1);
    assert(plan_ids((u32[]){0x054c09c0, 0x054c09cf}, 2, &plan) == -4); /* would catch the DualShock 4 */
    assert(plan_ids((u32[]){0x054c09cc}, 1, &plan) == -3 && plan_ids((u32[]){0x045e0000}, 1, &plan) == -2);
}''', 'decode.c', 'ids.c', 'xbox.c', 'dualsense.c')
print('Controller decoding and settings passed')
