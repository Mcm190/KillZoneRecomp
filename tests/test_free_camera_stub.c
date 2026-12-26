/* The free camera's stub (src/free_camera_hook.h) run for real, Windows and Linux: built in executable memory
 * behind a stand-in for the game's camera code (rbx = the view, as at 0xd92e8e), it must call visit(view, refresh)
 * with the System V argument order and a 16-byte aligned stack, and jump back to the resume address. On Linux the
 * loader calls free_camera_visit through this stub (probe.c install_free_camera; Linux port of the free camera). */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#ifdef _WIN32
#include <windows.h>
#else
#include <sys/mman.h>
#endif
#include "free_camera_hook.h"

#define SYSV __attribute__((sysv_abi))

static int refreshed, visited;
static uintptr_t seen_view, seen_refresh, seen_rsp;

static SYSV void refresh(uintptr_t view) {
    assert(view == seen_view);
    ++refreshed;
}
static SYSV void visit(uintptr_t view, uintptr_t refresh_fn) {
    seen_view = view;
    seen_refresh = refresh_fn;
    seen_rsp = (uintptr_t)__builtin_frame_address(0) + 16; /* rsp before the call pushed the return address */
    ++visited;
    ((SYSV void (*)(uintptr_t))refresh_fn)(view); /* as free_camera_visit ends */
}

int main(void) {
#ifdef _WIN32
    unsigned char *page = VirtualAlloc(NULL, 4096, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE);
    assert(page);
#else
    unsigned char *page = mmap(NULL, 4096, PROT_READ | PROT_WRITE | PROT_EXEC, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    assert(page != MAP_FAILED);
#endif
    memset(page, 0xcc, 4096);
    /* entry (System V): push rbx; mov rbx,rdi; jmp stub      resume: pop rbx; ret */
    unsigned char *entry = page, *resume = page + 64, *stub = page + 128;
    const unsigned char enter[] = {0x53, 0x48, 0x89, 0xfb, 0xe9, 0, 0, 0, 0};
    memcpy(entry, enter, sizeof(enter));
    const int32_t to_stub = (int32_t)(stub - (entry + sizeof(enter)));
    memcpy(entry + 5, &to_stub, 4);
    resume[0] = 0x5b; /* pop rbx */
    resume[1] = 0xc3; /* ret */
    assert(gow3_free_camera_build_stub(stub, (uintptr_t)stub, (uintptr_t)visit, (uintptr_t)resume) ==
           GOW3_FREE_CAMERA_STUB);

    /* The view: [view] is its vtable, [vtable+0x90] the refresh the game would call. */
    uintptr_t vtable[0x98 / 8] = {0};
    vtable[0x90 / 8] = (uintptr_t)refresh;
    uintptr_t view_object[4] = {(uintptr_t)vtable, 0, 0, 0};
    seen_view = (uintptr_t)view_object;

    for (int i = 1; i <= 3; ++i) {
        ((SYSV void (*)(uintptr_t))entry)((uintptr_t)view_object);
        assert(visited == i && refreshed == i);
        assert(seen_view == (uintptr_t)view_object && seen_refresh == (uintptr_t)refresh);
        assert(seen_rsp % 16 == 0); /* the call kept the System V alignment */
    }
    puts("free camera stub: visit(view, refresh) called 3 times, refresh run, stack aligned, back at resume");
    return 0;
}
