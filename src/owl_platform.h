/* OWL: small platform functions for the loader's hooks (probe.c), Windows and Linux.
 * Groundwork for the Linux port (owl-tools/research/LINUX-PORT-PLAN.md): the Windows bodies are
 * the calls probe.c made before, the Linux ones are their counterparts. tests/test_owl_platform.c
 * checks both through the same cases (it runs on Windows here; on Linux once that build exists).
 * Linux: define _GNU_SOURCE before the first system header (process_vm_readv/writev). */
#ifndef OWL_PLATFORM_H
#define OWL_PLATFORM_H

#include <stddef.h>
#include <stdint.h>

#ifdef _WIN32
#include <windows.h>
#else
#include <sys/types.h>
#include <sys/uio.h>
#include <unistd.h>
#endif

/* Copies guest memory without faulting: 1 when all `size` bytes were read, 0 when any of them is
 * unmapped or unreadable (the game's object is gone or not created yet). Windows:
 * ReadProcessMemory on this process. Linux: process_vm_readv on this process, which fails with
 * EFAULT instead of raising SIGSEGV. */
static inline int owl_guest_read(uintptr_t address, void *out, size_t size) {
#ifdef _WIN32
    SIZE_T got = 0;
    return ReadProcessMemory(GetCurrentProcess(), (const void *)address, out, size, &got) && got == size;
#else
    struct iovec local = {out, size}, remote = {(void *)address, size};
    return process_vm_readv(getpid(), &local, 1, &remote, 1, 0) == (ssize_t)size;
#endif
}

/* The same for writes: 1 when all `size` bytes were written. Neither platform writes a read-only
 * data page (tests/test_owl_platform.c); the hooks write writable game data only. */
static inline int owl_guest_write(uintptr_t address, const void *in, size_t size) {
#ifdef _WIN32
    SIZE_T done = 0;
    return WriteProcessMemory(GetCurrentProcess(), (void *)address, in, size, &done) && done == size;
#else
    struct iovec local = {(void *)in, size}, remote = {(void *)address, size};
    return process_vm_writev(getpid(), &local, 1, &remote, 1, 0) == (ssize_t)size;
#endif
}

#endif
