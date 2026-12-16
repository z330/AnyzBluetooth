from common import run

# Offsets of the checks on firmware 10.01: slot A vendor and product, then slot B vendor and range.
run(r'''
#include "allowlist.h"
static const u32 sites[6][4] = {
    {0x5a5c46, 0x5a5c76, 0x5a5c51, 0x5a5c61}, {0x5a64b6, 0x5a64e9, 0x5a64c1, 0x5a64ce},
    {0x5aa278, 0x5aab0e, 0x5aa286, 0x5aa295}, {0x5aa62d, 0x5aab9e, 0x5aa638, 0x5aa649},
    {0x5aa6ab, 0x5aae6a, 0x5aa6b6, 0x5aa6c4}, {0x5b5a29, 0x5b5a80, 0x5b5a33, 0x5b5a3e}};
static void put(u8* m, u32 at, u32 value) { m[at - 1] = 0x3d; memcpy(m + at, &value, 4); }
int main(void) {
    u8* m = calloc(1, AOB_SAFE_SCAN_END);
    for (int i = 0; i < 6; ++i) {
        put(m, sites[i][0], 0x44f); put(m, sites[i][1], 0x1000);
        put(m, sites[i][2], 0x6f8); memcpy(m + sites[i][3], "\xaf\x1f\0\0\x66\x83\xf8\x02", 8);
    }
    struct Edit edits[MAX_EDITS];
    IdPlan one = {.a_vendor = 0x45e, .a_product = 0x2fd}, pair = {.b_vendor = 0x57e, .b_first = 0x2006, .b_count = 2};
    IdPlan plan = {0x45e, 0x2fd, 0x57e, 0x2006, 0, 4};
    assert(plan_edits((u64)m, &one, edits) == 12 && plan_edits((u64)m, &pair, edits) == 12);
    assert(plan_edits((u64)m, &plan, edits) == 30);
    u8* before = malloc(AOB_SAFE_SCAN_END);
    memcpy(before, m, AOB_SAFE_SCAN_END);
    for (int i = 0; i < 30; ++i) {
        assert(peek((u64)m + edits[i].offset, edits[i].size) == edits[i].original);
        poke((u64)m + edits[i].offset, edits[i].size, edits[i].replacement);
    }
    for (int i = 0; i < 6; ++i) {
        u32 v[4]; for (int k = 0; k < 4; ++k) memcpy(&v[k], m + sites[i][k], 4);
        u8 limit = m[sites[i][3] + 7];
        assert(v[0] == 0x45e && v[1] == 0x2fd && v[2] == 0x57e && limit == 4);
        for (u32 id = 0; id < 0x10000; ++id) assert(((u16)(id + v[3]) < limit) == (id >= 0x2006 && id <= 0x2009));
    }
    assert(plan_edits((u64)m, &one, edits + 0) < 0);   /* already changed: refuse */
    memcpy(m, before, AOB_SAFE_SCAN_END);
    free(before);
    free(m);
}''')
print('Allowlist planning passed')
