/* src/owl_platform.h: guest memory reads and writes that fail instead of faulting (the hooks in
 * probe.c read the game's objects with them). The same cases, and results, on Windows and Linux. */
#define _GNU_SOURCE /* Linux: process_vm_readv, MAP_ANONYMOUS */
#undef NDEBUG
#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "owl_platform.h"

#ifndef _WIN32
#include <sys/mman.h>
#endif

enum { PAGE = 4096 };

/* Two pages: the first readable and writable, the second without access. */
static unsigned char *two_pages(void) {
#ifdef _WIN32
    unsigned char *p = VirtualAlloc(NULL, 2 * PAGE, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
    DWORD old;
    assert(p && VirtualProtect(p + PAGE, PAGE, PAGE_NOACCESS, &old));
#else
    unsigned char *p = mmap(NULL, 2 * PAGE, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    assert(p != MAP_FAILED && !mprotect(p + PAGE, PAGE, PROT_NONE));
#endif
    return p;
}

static void make_read_only(unsigned char *p) {
#ifdef _WIN32
    DWORD old;
    assert(VirtualProtect(p, PAGE, PAGE_READONLY, &old));
#else
    assert(!mprotect(p, PAGE, PROT_READ));
#endif
}

int main(void) {
    unsigned char *p = two_pages();
    for (int i = 0; i < PAGE; ++i) p[i] = (unsigned char)i;

    unsigned char got[16] = {0};
    assert(owl_guest_read((uintptr_t)p + 100, got, sizeof(got)) == 1);
    for (int i = 0; i < 16; ++i) assert(got[i] == (unsigned char)(100 + i));

    const uint32_t value = 0x3f000000u; /* 0.5f, as the music volume hook writes */
    assert(owl_guest_write((uintptr_t)p + 8, &value, sizeof(value)) == 1);
    uint32_t back = 0;
    memcpy(&back, p + 8, 4);
    assert(back == value);

    /* No access, a range running into it, and a null object: 0, and the process lives on. */
    memset(got, 0xaa, sizeof(got));
    assert(owl_guest_read((uintptr_t)p + PAGE, got, 8) == 0);
    assert(owl_guest_read((uintptr_t)p + PAGE - 4, got, 8) == 0);
    assert(owl_guest_read(0, got, 8) == 0);
    assert(owl_guest_write((uintptr_t)p + PAGE, &value, sizeof(value)) == 0);
    assert(owl_guest_write(0, &value, sizeof(value)) == 0);

    /* Read-only data: readable, not writable, on both (measured on Windows 11: WriteProcessMemory
     * does not lift PAGE_READONLY of private memory, like process_vm_writev). */
    make_read_only(p);
    assert(owl_guest_read((uintptr_t)p, got, 4) == 1 && got[1] == 1);
    assert(owl_guest_write((uintptr_t)p + 16, &value, sizeof(value)) == 0);
    assert(p[16] == 16);
    puts("PASS: owl platform guest memory access");
    return 0;
}
