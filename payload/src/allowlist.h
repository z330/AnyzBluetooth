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


struct Edit {
    u32 offset, original, replacement;
};

#define MAX_EDITS 24

static int find_one(const u8* text, u32 start, u32 value, u32* offset) {
    unsigned found = 0;

    for (u32 at = start; at < start + 0x20; ++at)
        if (*(const volatile u32*)(text + at) == value) {
            *offset = at;
            ++found;
        }

    return found == 1 ? 0 : -1;
}

/* Lists the numbers to change so the checks accept the planned IDs.
 * Returns the number of edits, or a negative error. */
static int plan_edits(u64 base, const IdPlan* plan, struct Edit* edits) {
    struct PatchRequest request = {0};
    u32 offsets[12], pairs = 0, lock, unlock, n = 0;
    int rc = aob_find_allowlist_offsets(base, offsets, &pairs, &lock, &unlock, &request);

    if (rc) return -rc;
    if (pairs != 6 || (!plan->a && !plan->b)) return -1;

    for (u32 i = 0; i < pairs; ++i) {
        if (plan->a) {
            edits[n++] = (struct Edit){offsets[2 * i], 0x044f, plan->a >> 16};
            edits[n++] = (struct Edit){offsets[2 * i + 1], 0x1000, plan->a & 0xffff};
        }

        if (!plan->b) continue;
        u32 vendor, range;

        if (find_one((const u8*)base, offsets[2 * i] + 4, 0x06f8, &vendor) ||
            find_one((const u8*)base, vendor + 4, 0x1faf, &range)) return -2;
        edits[n++] = (struct Edit){vendor, 0x06f8, plan->b >> 16};
        /* The kernel adds this and accepts results 0 and 1, so product and product + 1. */
        edits[n++] = (struct Edit){range, 0x1faf, (0x10000 - (plan->b & 0xffff)) & 0xffff};
    }

    return (int)n;
}
#endif
