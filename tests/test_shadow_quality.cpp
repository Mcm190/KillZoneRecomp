// Sun shadow quality (src/shadow_quality_hook.h): levels, sites on a synthetic image, and the cascade
// record stub run on fake SunLight records and a fake stack.
#include <cassert>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <vector>
#ifdef _WIN32
#include <windows.h>
#else
#include <sys/mman.h>
#endif
#include "../src/shadow_quality_hook.h"

static std::vector<unsigned char> Bytes(const char* pattern) {
    int parsed[GOW3_SIGNATURE_MAX];
    const unsigned n = gow3_signature_parse(pattern, parsed);
    assert(n);
    std::vector<unsigned char> out(n);
    for (unsigned i = 0; i < n; ++i) out[i] = parsed[i] < 0 ? 0 : (unsigned char)parsed[i];
    return out;
}

static unsigned char* Executable(size_t size) {
#ifdef _WIN32
    void* p = VirtualAlloc(nullptr, size, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE);
#else
    void* p = mmap(nullptr, size, PROT_READ | PROT_WRITE | PROT_EXEC, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
#endif
    assert(p);
    return static_cast<unsigned char*>(p);
}

// RunStub(r13, fake stack, stub): r13 = the SunLight resource, rsp = the fake stack, rbx = 0x1234,
// then jumps to the stub, which returns to shadow_resume (the "site + 13" it was built for).
extern "C" __attribute__((sysv_abi)) void RunStub(uintptr_t r13, uintptr_t stack, uintptr_t stub);
extern "C" char shadow_resume[];
asm(R"(
    .text
    .globl RunStub
RunStub:
    push %rbx
    push %r13
    push %rbp
    mov %rsp, %rbp
    mov %rdi, %r13
    mov %rsi, %rsp
    mov $0x1234, %ebx
    jmp *%rdx
    .globl shadow_resume
shadow_resume:
    mov %rbp, %rsp
    pop %rbp
    pop %r13
    pop %rbx
    ret
)");

int main() {
    // Levels and their memory.
    assert(gow3_shadow_map_size(GOW3_SHADOW_STANDARD) == 1536 && gow3_shadow_map_size(GOW3_SHADOW_HIGH) == 2048 &&
           gow3_shadow_map_size(GOW3_SHADOW_ULTRA) == 3072 && gow3_shadow_map_size(GOW3_SHADOW_MAX) == 4096 &&
           gow3_shadow_map_size(7) == 1536);
    assert(!strcmp(gow3_shadow_quality_name(GOW3_SHADOW_MAX), "max") && !strcmp(gow3_shadow_quality_name(0), "standard") &&
           !strcmp(gow3_shadow_quality_name(GOW3_SHADOW_ULTRA), "ultra") && !strcmp(gow3_shadow_quality_name(1), "high"));
    // Video memory limits (same as scripts/shadow_options.py and launcher/data/vram_tiers.json).
    assert(gow3_shadow_quality_cap(GOW3_SHADOW_MAX, -1, 0) == GOW3_SHADOW_MAX);
    assert(gow3_shadow_quality_cap(GOW3_SHADOW_MAX, 1, 0) == GOW3_SHADOW_STANDARD);
    assert(gow3_shadow_quality_cap(GOW3_SHADOW_HIGH, -1, 4096) == GOW3_SHADOW_STANDARD);
    assert(gow3_shadow_quality_cap(GOW3_SHADOW_HIGH, 0, 3072) == GOW3_SHADOW_STANDARD);
    assert(gow3_shadow_quality_cap(GOW3_SHADOW_MAX, -1, 6144) == GOW3_SHADOW_ULTRA);
    assert(gow3_shadow_quality_cap(GOW3_SHADOW_ULTRA, -1, 6144) == GOW3_SHADOW_ULTRA);
    assert(gow3_shadow_quality_cap(GOW3_SHADOW_HIGH, -1, 6144) == GOW3_SHADOW_HIGH);
    assert(gow3_shadow_quality_cap(GOW3_SHADOW_MAX, 0, 8192) == GOW3_SHADOW_MAX);
    assert(gow3_shadow_quality_parse("standard") == 0 && gow3_shadow_quality_parse("High") == 1 &&
           gow3_shadow_quality_parse(" ultra") == 2 && gow3_shadow_quality_parse("2048") == 1 &&
           gow3_shadow_quality_parse("2") == 2 && gow3_shadow_quality_parse("4096") == 3 &&
           gow3_shadow_quality_parse("MAX") == 3 && gow3_shadow_quality_parse("8192") == -1 &&
           gow3_shadow_quality_parse("") == -1 && gow3_shadow_quality_parse(nullptr) == -1);
    // Two host images (measured 2026-12-24: two D32Sfloat images of the side at every level).
    assert(gow3_shadow_maps_mib(1536) == 18 && gow3_shadow_maps_mib(2048) == 32 && gow3_shadow_maps_mib(3072) == 72 &&
           gow3_shadow_maps_mib(4096) == 128);

    // The five size sites, found once each in a synthetic image, hold 1536 at their offset; the
    // writer changes 1536 only.
    std::vector<unsigned char> image(0x2000, 0xcc);
    const Gow3Signature* sites[1 + GOW3_SHADOW_WIDTH_SITES] = {&gow3_shadow_height_site};
    for (unsigned i = 0; i < GOW3_SHADOW_WIDTH_SITES; ++i) sites[1 + i] = &gow3_shadow_width_sites[i];
    for (unsigned i = 0; i < 1 + GOW3_SHADOW_WIDTH_SITES; ++i) {
        const auto code = Bytes(sites[i]->pattern);
        std::memcpy(image.data() + 0x100 + i * 0x40, code.data(), code.size());
    }
    for (unsigned i = 0; i < 1 + GOW3_SHADOW_WIDTH_SITES; ++i) {
        const uint64_t at = gow3_signature_find(image.data(), image.size(), sites[i]);
        assert(at == 0x100 + i * 0x40 + sites[i]->at);
        uint32_t value;
        std::memcpy(&value, image.data() + at, 4);
        assert(value == 1536);
        assert(gow3_shadow_write_size(image.data() + at, 3072));
        std::memcpy(&value, image.data() + at, 4);
        assert(value == 3072);
        assert(gow3_shadow_write_size(image.data() + at, 3072));  // already written
        assert(!gow3_shadow_write_size(image.data() + at, 2048)); // not 1536: left alone
        std::memcpy(&value, image.data() + at, 4);
        assert(value == 3072);
    }
    // The height's high half (the next descriptor field, -1) is not touched.
    const uint64_t height = gow3_signature_find(image.data(), image.size(), &gow3_shadow_height_site);
    assert(height == UINT64_MAX); // the pattern no longer matches once its 1536 is gone
    assert(image[0x100 + 6] == 0xff && image[0x100 + 9] == 0xff);

    // The cascade site: the 13 bytes the stub replays are the three moves at `at`.
    const auto cascade = Bytes(gow3_shadow_cascade_site.pattern);
    const unsigned char moves[] = {0x48, 0x89, 0x5c, 0x24, 0x08, 0x48, 0x8b, 0x44, 0x24, 0x48, 0x89, 0x04, 0x24};
    assert(std::memcmp(cascade.data() + gow3_shadow_cascade_site.at, moves, sizeof moves) == 0);
    assert(sizeof moves == GOW3_SHADOW_CASCADE_LENGTH);

    // The stub on fake records: the 1536 ones become the side, others stay; the game's values are
    // recorded; the moved instructions still run; r13 = 0 is skipped.
    unsigned char* stub = Executable(4096);
    static Gow3ShadowCell cell;
    std::memset(&cell, 0, sizeof cell);
    // The stub's rel32 jump lands on a pad in the same buffer (the buffer may be far from this
    // program), which goes on to shadow_resume: movabs r11,shadow_resume; jmp r11.
    unsigned char* pad = stub + 2048;
    const uint64_t resume = reinterpret_cast<uintptr_t>(shadow_resume);
    pad[0] = 0x49; pad[1] = 0xbb; std::memcpy(pad + 2, &resume, 8); pad[10] = 0x41; pad[11] = 0xff; pad[12] = 0xe3;
    const uintptr_t site = reinterpret_cast<uintptr_t>(pad) - GOW3_SHADOW_CASCADE_LENGTH;
    const unsigned length = gow3_shadow_cascade_build_stub(stub, reinterpret_cast<uintptr_t>(stub), site, &cell, 2048);
    assert(length > 0 && length < 2048);
    std::vector<unsigned char> sun(0x200, 0);
    const uint32_t game[GOW3_SHADOW_CASCADES] = {1536, 1536, 1024, 1536, 0};
    for (unsigned i = 0; i < GOW3_SHADOW_CASCADES; ++i) {
        std::memcpy(sun.data() + 0xd0 + 0x24 * i, &game[i], 4);
        const float before = 7.0f + i, after = 9.0f + i; // the record's neighbours stay
        std::memcpy(sun.data() + 0xcc + 0x24 * i, &before, 4);
        std::memcpy(sun.data() + 0xd4 + 0x24 * i, &after, 4);
    }
    alignas(16) static uint64_t stack[64];
    std::memset(stack, 0, sizeof stack);
    stack[9] = 0xabcdef0011223344ull; // [rsp+0x48]
    RunStub(reinterpret_cast<uintptr_t>(sun.data()), reinterpret_cast<uintptr_t>(stack), reinterpret_cast<uintptr_t>(stub));
    assert(stack[1] == 0x1234);                          // mov [rsp+8],rbx
    assert((uint32_t)stack[0] == 0x11223344u);           // mov rax,[rsp+0x48]; mov [rsp],eax
    assert(cell.passes == 1);
    const uint32_t want[GOW3_SHADOW_CASCADES] = {2048, 2048, 1024, 2048, 0};
    for (unsigned i = 0; i < GOW3_SHADOW_CASCADES; ++i) {
        uint32_t now;
        float before, after;
        std::memcpy(&now, sun.data() + 0xd0 + 0x24 * i, 4);
        std::memcpy(&before, sun.data() + 0xcc + 0x24 * i, 4);
        std::memcpy(&after, sun.data() + 0xd4 + 0x24 * i, 4);
        assert(now == want[i] && cell.seen[i] == game[i]);
        assert(before == 7.0f + i && after == 9.0f + i);
    }
    // Every frame again: nothing changes any more, the cell now sees the new sizes.
    RunStub(reinterpret_cast<uintptr_t>(sun.data()), reinterpret_cast<uintptr_t>(stack), reinterpret_cast<uintptr_t>(stub));
    assert(cell.passes == 2);
    for (unsigned i = 0; i < GOW3_SHADOW_CASCADES; ++i) {
        uint32_t now;
        std::memcpy(&now, sun.data() + 0xd0 + 0x24 * i, 4);
        assert(now == want[i] && cell.seen[i] == want[i]);
    }
    // No SunLight resource: only the moves run.
    stack[1] = 0;
    RunStub(0, reinterpret_cast<uintptr_t>(stack), reinterpret_cast<uintptr_t>(stub));
    assert(cell.passes == 2 && stack[1] == 0x1234);

    std::puts("PASS: shadow quality (levels, size sites, cascade record stub)");
    return 0;
}
