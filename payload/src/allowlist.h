#ifndef ALLOWLIST_H
#define ALLOWLIST_H
#include "ids.h"
/* Finds the built-in third-party controller checks in kernel text.
 * Each check accepts 044f:1000 (slot A) or 06f8:e051-e052 (slot B). */
struct PatchRequest {
    u32 n_vid_found;
    u32 n_pid_found;
    u32 discovered_vids[8];
    u32 discovered_pids[128];
};

static inline int aob_is_cmp_imm(const u8* p) {
    u8 b1 = p[-1];
    u8 b2 = p[-2];
    u8 b3 = p[-3];

    if (b1 == 0x3D) return 1;

    if (b2 == 0x81 && ((b1 >> 3) & 7) == 7) return 1;
    if (b3 == 0x81 && ((b2 >> 3) & 7) == 7) return 1;
    return 0;
}

#define AOB_SAFE_SCAN_START 0x004E0000UL
#define AOB_SAFE_SCAN_END 0x00660000UL

static int aob_find_allowlist_offsets(u64 base, u32 out_offsets[12], u32* out_count, u32* out_lock, u32* out_unlock, struct PatchRequest* req) {
    u32 vids[8];
    u32 pids[128];
    int n_vid = 0, n_pid = 0;

    for (u64 a = base + AOB_SAFE_SCAN_START; a + 4 <= base + AOB_SAFE_SCAN_END; ++a) {

        if (*(const volatile u32*)a == 0x0000044FUL) {

            if (aob_is_cmp_imm((const u8*)a)) {
                if (n_vid == 8) {
                    req->n_vid_found = 9;
                    return 0x318;
                }
                vids[n_vid] = (u32)(a - base);
                req->discovered_vids[n_vid] = vids[n_vid];
                ++n_vid;
            }
        }
    }

    if (req) {
        req->n_vid_found = n_vid;
        for (int i = 0; i < n_vid && i < 8; ++i) req->discovered_vids[i] = vids[i];
    }

    if (n_vid < 5 || n_vid > 6) {
        return 0x310 + n_vid;
    }

    u64 pid_win_start = (base + vids[0] > 0x800) ? (base + vids[0] - 0x800) : (base + vids[0]);
    u64 pid_win_end = base + vids[n_vid - 1] + 0x8000;

    if (pid_win_end > base + AOB_SAFE_SCAN_END) pid_win_end = base + AOB_SAFE_SCAN_END;

    for (u64 a = pid_win_start; a + 4 <= pid_win_end; ++a) {

        if (*(const volatile u32*)a == 0x00001000UL) {

            if (aob_is_cmp_imm((const u8*)a)) {
                if (n_pid == 128) {
                    req->n_pid_found = 129;
                    return 0x328;
                }
                pids[n_pid] = (u32)(a - base);
                req->discovered_pids[n_pid] = pids[n_pid];
                ++n_pid;
            }
        }
    }

    if (req) {
        req->n_pid_found = n_pid;
        for (int i = 0; i < n_pid && i < 128; ++i) req->discovered_pids[i] = pids[i];
    }

    if (n_pid < 5) {
        return 0x320 + n_pid;
    }

    int pid_used[128] = {0};
    u32 pairs = 0;

    for (int i = 0; i < n_vid && pairs < 6; ++i) {
        u32 v = vids[i];
        int best_idx = -1;
        u32 best_dist = 0xFFFFFFFFU;

        for (int j = 0; j < n_pid; ++j) {
            if (pid_used[j]) continue;
            u32 p = pids[j];

            if (p > v && (p - v) < 4096) {
                u32 dist = p - v;

                if (dist < best_dist) {
                    best_dist = dist;
                    best_idx = j;
                }
            }
        }

        if (best_idx < 0) {

            for (int j = 0; j < n_pid; ++j) {
                if (pid_used[j]) continue;
                u32 p = pids[j];
                u32 dist = (p > v) ? (p - v) : (v - p);

                if (dist < best_dist) {
                    best_dist = dist;
                    best_idx = j;
                }
            }
        }

        if (best_idx >= 0) {
            pid_used[best_idx] = 1;
            out_offsets[2 * pairs] = v;
            out_offsets[2 * pairs + 1] = pids[best_idx];
            ++pairs;
        }
    }

    if (pairs != (u32)n_vid) {
        return 0x330 + pairs;
    }

    *out_count = pairs;

    *out_lock = 0;
    *out_unlock = 0;

    return 0;
}


/* One write of size 1, 4 or 8, so an instruction never changes in more steps than it must. */
struct Edit {
    u32 offset, size;
    u64 original, replacement;
};

#define MAX_EDITS 32

static u64 peek(u64 at, u32 size) {
    return size == 1 ? *(volatile u8*)at : size == 4 ? *(volatile u32*)at : *(volatile u64*)at;
}

static void poke(u64 at, u32 size, u64 value) {
    if (size == 1)
        *(volatile u8*)at = (u8)value;
    else if (size == 4)
        *(volatile u32*)at = (u32)value;
    else
        *(volatile u64*)at = value;
}

static int find_one(const u8* text, u32 start, u32 value, u32* offset) {
    unsigned found = 0;

    for (u32 at = start; at < start + 0x20; ++at)
        if (*(const volatile u32*)(text + at) == value) {
            *offset = at;
            ++found;
        }

    return found == 1 ? 0 : -1;
}

/* Turns "cmp $0x1000, reg" into a comparison of the product's upper byte. at is where 0x1000 is. */
static int family_edit(u64 base, u32 at, u8 high, struct Edit* edit) {
    const u8* imm = (const u8*)(base + at);

    if (imm[-2] == 0x81 && imm[-1] == 0xf9) { /* cmp $high, %ch; three-byte nop */
        *edit = (struct Edit){at - 2, 8, peek(base + at - 2, 8), 0};
        edit->replacement = (edit->original & ~0xffffffffffffUL) | 0x001f0f00fd80UL | (u64)high << 16;
    } else if (imm[-2] == 0x81 && imm[-1] == 0xfe) {
        /* %esi has no name for its second byte, so "movzwl 0x2a(..), %esi" loads byte 0x2b instead. */
        if (imm[-6] != 0x0f || imm[-5] != 0xb7 || (imm[-4] & 0xf8) != 0x70 || imm[-3] != 0x2a) return -1;
        *edit = (struct Edit){at - 6, 8, peek(base + at - 6, 8), 0};
        edit->replacement = (edit->original & 0x0000ffff00ff00ffUL) | 0x2b00b600UL | (u64)high << 48;
    } else if (imm[-1] == 0x3d) { /* cmp $high, %ah; two-byte nop */
        *edit = (struct Edit){at - 1, 8, peek(base + at - 1, 8), 0};
        edit->replacement = (edit->original & ~0xffffffffffUL) | 0x906600fc80UL | (u64)high << 16;
    } else
        return -1;

    return 0;
}

/* Lists the changes that make the checks accept the planned IDs.
 * Returns the number of edits, or a negative error. */
static int plan_edits(u64 base, const IdPlan* plan, struct Edit* edits) {
    struct PatchRequest request = {0};
    u32 offsets[12], pairs = 0, lock, unlock, n = 0;
    int rc = aob_find_allowlist_offsets(base, offsets, &pairs, &lock, &unlock, &request);

    if (rc) return -rc;
    if (pairs != 6 || (!plan->a_vendor && !plan->b_vendor)) return -1;

    for (u32 i = 0; i < pairs; ++i) {
        if (plan->a_vendor) {
            edits[n++] = (struct Edit){offsets[2 * i], 4, 0x044f, plan->a_vendor};
            if (!plan->a_family)
                edits[n++] = (struct Edit){offsets[2 * i + 1], 4, 0x1000, plan->a_product};
            else if (family_edit(base, offsets[2 * i + 1], (u8)(plan->a_product >> 8), &edits[n++]))
                return -3;
        }

        if (!plan->b_vendor) continue;
        u32 vendor, range, limit = 0;

        if (find_one((const u8*)base, offsets[2 * i] + 4, 0x06f8, &vendor) ||
            find_one((const u8*)base, vendor + 4, 0x1faf, &range)) return -2;

        /* "cmp $2, %ax", %cx or %si */
        for (u32 at = range + 4; at < range + 0x14 && !limit; ++at) {
            const volatile u8* c = (const volatile u8*)(base + at);

            if (c[0] == 0x66 && c[1] == 0x83 && (c[2] & 0xf8) == 0xf8 && c[3] == 2) limit = at + 3;
        }

        if (!limit) return -4;
        edits[n++] = (struct Edit){vendor, 4, 0x06f8, plan->b_vendor};
        /* The kernel adds this, then accepts results below the limit. */
        edits[n++] = (struct Edit){range, 4, 0x1faf, (0x10000u - plan->b_first) & 0xffff};
        if (plan->b_count > 2) edits[n++] = (struct Edit){limit, 1, 2, plan->b_count};
    }

    return (int)n;
}
#endif
