/* Installs /data/pkg/AnyzBluetooth.pkg (by its real path, as the system moves it within /user), so a new build can be tried without the PS4 menus. */
#include "anyzbt.h"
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

__attribute__((section(".text.entry"))) int _start(void) {
    const char* package = "/user/data/pkg/AnyzBluetooth.pkg";
    int (*load)(const char*, u64, void*, u32, void*, int*) = 0;
    int (*init)(void) = 0, (*install)(const char*, void*) = 0;

    call3(136, (long)ANYZBT_DIR, 0777, 0);
    long log = call3(5, (long)ANYZBT_DIR "/install.txt", 0x601, 0666);

    if (log < 0) return 1;
    call3(591, 0x2001, (long)"sceKernelLoadStartModule", (long)&load);
    int module = load ? load("/system/common/lib/libSceAppInstUtil.sprx", 0, 0, 0, 0, 0) : -1;

    record(log, "load", module);

    if (module >= 0) {
        record(log, "find_init", call3(591, module, (long)"sceAppInstUtilInitialize", (long)&init));
        record(log, "find_install", call3(591, module, (long)"sceAppInstUtilAppInstallPkg", (long)&install));
        if (init) record(log, "init", init());
        if (init && install) record(log, "install", install(package, 0));
    }

    call3(6, log, 0, 0);

    return 0;
}
