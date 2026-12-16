/* Read-only: copies the kernel text range scanned by allowlist.h to /data/anyzbt_probe.bin.
 * Nothing in the kernel is modified. */
typedef unsigned long u64;
typedef unsigned int u32;
typedef unsigned char u8;

#define SCAN_START 0x004E0000UL
#define SCAN_END 0x00660000UL
/* Kept small: the loader may run this on a thread with little stack. */
#define CHUNK 0x400UL

__attribute__((noinline)) static long call3(long number, long a, long b, long c) {
    long result;

    __asm__ volatile("syscall; jnc 1f; neg %%rax; 1:"
                     : "=a"(result), "+D"(a), "+S"(b), "+d"(c)
                     : "a"(number) : "rcx", "r8", "r9", "r10", "r11", "cc", "memory");
    return result;
}

struct CopyRequest {
    u64 offset;
    u8* destination;
};
struct CopyArgs {
    void* function;

    struct CopyRequest* request;
};

static int copy_text(void* thread, struct CopyArgs* args) {
    (void)thread;
    u32 low, high;

    __asm__ volatile("rdmsr" : "=a"(low), "=d"(high) : "c"(0xc0000082));
    u64 base = (((u64)high << 32) | low) - 0x1c0;

    if ((base >> 48) != 0xffff || (base & 0x3fff) || !args || !args->request) return 22;
    u64 offset = args->request->offset;

    if (offset < SCAN_START || offset + CHUNK > SCAN_END) return 22;
    const volatile u8* source = (const volatile u8*)(base + offset);

    for (u64 i = 0; i < CHUNK; ++i) args->request->destination[i] = source[i];
    return 0;
}

__attribute__((section(".text.entry"))) int _start(void) {
    u8 buffer[CHUNK];
    long fd = call3(5, (long)"/data/anyzbt_probe.bin", 0x601, 0666);

    if (fd < 0) return 1;

    for (u64 offset = SCAN_START; offset < SCAN_END; offset += CHUNK) {
        /* Touch every page first so the kernel-mode copy cannot fault. */
        for (u64 i = 0; i < CHUNK; ++i) ((volatile u8*)buffer)[i] = 0;
        struct CopyRequest request = {offset, buffer};

        if (call3(11, (long)copy_text, (long)&request, 0)) break;
        if (call3(4, fd, (long)buffer, CHUNK) != (long)CHUNK) break;
    }

    call3(6, fd, 0, 0);

    return 0;
}
