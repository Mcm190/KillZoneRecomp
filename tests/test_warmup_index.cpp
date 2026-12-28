// SPDX-FileCopyrightText: Copyright 2026 OWL fork
// SPDX-License-Identifier: GPL-2.0-or-later
// Reader of the shader warm-up (vk_warmup_files). Without arguments: checks on built data.
//
//   warmup-index-test <ship folder> [<game folder> <dump folder> [count]]
//
// The ship folder holds ship-locations.tsv and variants.list.gz (warmup/ in the source tree).
// With a game folder and a folder of OWL shader dumps (GOW3_DUMP_SHADERS), every listed shader
// that has a dump is read from the game files and compared with it byte for byte.
// Failures print FAIL and exit 1: no assert(), which would open a dialog on Windows.

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <set>
#include <string>

#include "video_core/renderer_vulkan/vk_warmup_files.h"

using namespace Vulkan::Warmup;

static int failures;

static void Check(bool ok, const std::string& what) {
    if (!ok) {
        ++failures;
        std::printf("FAIL %s\n", what.c_str());
    }
}

static void Put32(std::vector<u8>& out, u32 value) {
    for (int i = 0; i < 4; ++i) {
        out.push_back(u8(value >> (8 * i)));
    }
}

static void RecipeClasses() {
    using namespace Vulkan::Warmup;
    Check(ClassifyRecipe(true, false, false) == RecipeUse::Write, "no attributes: written anywhere");
    Check(ClassifyRecipe(true, true, true) == RecipeUse::Write, "attributes, dynamic input: written");
    Check(ClassifyRecipe(true, true, false) == RecipeUse::NeedsVertexLayout,
          "attributes without dynamic input: skipped");
    Check(ClassifyRecipe(false, true, true) == RecipeUse::MissingStage, "missing stage: skipped");
    Check(ClassifyRecipe(false, false, false) == RecipeUse::MissingStage, "missing stage wins");
}

static void MemoryRules() {
    using namespace Vulkan::Warmup;
    Check(IsLowCommit(11999) && !IsLowCommit(12000), "low commit threshold");
    Check(KeepPipeline(38000, 19000), "plenty of memory: keep");
    Check(!KeepPipeline(38000, 2000), "RAM short: do not keep");
    Check(!KeepPipeline(13000, 40000), "commit short: do not keep");
    // The RAM left for the game (issue: 32 GB PC with an RTX 5090 kept pipelines down to 2.4 GB free).
    Check(KeepRamReserveMiB(31860) == 7965, "32 GB PC: a quarter of its RAM stays free");
    Check(KeepRamReserveMiB(16000) == 4000 && KeepRamReserveMiB(8000) == KeepRamMiB &&
              KeepRamReserveMiB(65000) == 8192,
          "reserve between 2500 and 8192 MiB");
    Check(!KeepPipeline(30000, 2442, KeepRamReserveMiB(31860)), "the player's 2.4 GB free: stop keeping");
    Check(KeepPipeline(30000, 9000, KeepRamReserveMiB(31860)), "9 GB free on 32 GB: keep");
    Check(KeepPipeline(30000, 3000, 1000) && !KeepPipeline(30000, 2400, 1000),
          "the 1.3 floor still holds under a smaller reserve");
    // Which limit stopped the keep (measured 2026-12-25 on a 32679 MiB PC, reserve 8169).
    // A texture pack loads after the preload: its expected RAM stays free too (report 231799: 4K, pack
    // Best, 4800 kept, free RAM fell to 0.6-1.5 GB in play).
    Check(PackExpectedRamMiB(18629) == 5203 && PackExpectedRamMiB(0) == 0 && PackExpectedRamMiB(100000) == PackRamMaxMiB,
          "pack RAM follows the index entries, at most 6 GiB");
    Check(KeepRamReserveMiB(31860, 0) == KeepRamReserveMiB(31860), "no pack: the reserve is unchanged");
    Check(KeepRamReserveMiB(31860, 5203) == 7965 + 5203, "32 GB PC with pack Best: 13.2 GB stay free");
    Check(KeepRamReserveMiB(16000, 5203) == 9203 && KeepRamReserveMiB(8000, 5203) == 5000,
          "the pack never takes more than 5/8 of the RAM (16 GB: 9.2 GB; 8 GB: capped at 5 GB)");
    Check(!KeepPipeline(30000, 12000, KeepRamReserveMiB(31860, 5203)) &&
              KeepPipeline(30000, 14000, KeepRamReserveMiB(31860, 5203)),
          "with pack Best the keep stops at 13.2 GB free, where it used to go on down to 8 GB");
    Check(!KeepPipeline(30000, 2442, KeepRamReserveMiB(31860, 5203)), "the 2442 MB player case still stops");
    Check(CommitStoppedKeep(13662, 16414, KeepRamReserveMiB(32679)), "commit 13.7 GB, RAM 16.4 GB: the page file note");
    Check(!CommitStoppedKeep(16228, 7808, KeepRamReserveMiB(32679)), "RAM at its reserve: the RAM note");
    Check(!CommitStoppedKeep(13662, 8500, KeepRamReserveMiB(32679)), "both short: the RAM note");
    // The texture pack's free-RAM gate, with its two thresholds.
    Check(PackMayLoad(4000, true) && PackMayLoad(4000, false), "plenty of RAM: load");
    Check(!PackMayLoad(2000, true) && !PackMayLoad(2000, false), "little RAM: no new loads");
    Check(PackMayLoad(3000, true) && !PackMayLoad(3000, false), "between the thresholds: keep the state");
    // The pipeline use file: names with session counts, most used first, junk dropped.
    {
        const auto uses = ParseUses("g_0x00000000000000aa\r\n"
                                    "c_0x00000000000000bb 3\n"
                                    "g_0x00000000000000aa\n"
                                    "g_0x00000000000000cc 2\n"
                                    "x_0x00000000000000dd\n"
                                    "g_0x00000000000000ee 0\n"
                                    "g_0x00000000000000ff 1x\n"
                                    "g_0x0000000000000AB0\n"
                                    "g_0x12\n"
                                    "\n");
        Check(uses.size() == 3, "use file: three valid names");
        Check(uses.size() == 3 && uses[0] == std::make_pair(std::string("c_0x00000000000000bb"), 3u) &&
                  uses[1] == std::make_pair(std::string("g_0x00000000000000aa"), 2u) &&
                  uses[2] == std::make_pair(std::string("g_0x00000000000000cc"), 2u),
              "use file: counts summed, most used first, ties by name");
        const std::string text = FormatUses(uses, 2);
        Check(text == "c_0x00000000000000bb 3\ng_0x00000000000000aa 2\n", "use file: compacted and capped");
        Check(ParseUses(text) == PipelineUses(uses.begin(), uses.begin() + 2), "use file: round trip");
        Check(ParseUses("").empty() && FormatUses({}, 10).empty(), "use file: empty");
    }
    Check(ThreadsForRam(30000, 6) == 6 && ThreadsForRam(8000, 6) == 2 && ThreadsForRam(8000, 1) == 1 &&
              ThreadsForRam(3000, 6) == 1,
          "threads follow the free RAM");
}

static void TopUpStamps() {
    using Vulkan::Warmup::IsTopUp;
    const std::string now = "list 00000000000000aa binary 8 game 01.81\n";
    Check(IsTopUp("list 00000000000000bb binary 8 game 01.81\n", now), "older list tops up");
    Check(!IsTopUp(now, now), "same list: nothing to do");
    Check(!IsTopUp("list 00000000000000bb binary 7 game 01.81\n", now), "other build: no top-up");
    Check(!IsTopUp("list 00000000000000bb binary 8 game 01.82\n", now), "other game: no top-up");
    Check(!IsTopUp("", now), "empty stamp");
    Check(!IsTopUp("something else binary 8 game 01.81\n", now), "foreign stamp");
    Check(!IsTopUp("list 00000000000000bb\n", now), "stamp without a build");

    using Vulkan::Warmup::NeedsMotionTopUp;
    const std::string older = "list 00000000000000bb binary 8 game 01.81\n";
    Check(NeedsMotionTopUp(now, "", true), "seeded without an upscaler, the buffers exist now");
    Check(NeedsMotionTopUp(now, older, true), "motion shaders added for an older list only");
    Check(!NeedsMotionTopUp(now, now, true), "motion shaders added for this list already");
    Check(!NeedsMotionTopUp(now, "", false), "no object-motion buffers: nothing can be added");
    Check(!NeedsMotionTopUp("", "", true), "no stamp, no top-up");

    // A top-up takes "the cache holds this shader" from the .spv file's size.
    using Vulkan::Warmup::WholeBinary;
    Check(!WholeBinary(0), "an empty .spv is no shader");
    Check(!WholeBinary(16), "shorter than SPIR-V's header");
    Check(WholeBinary(20), "the header's five words");
    Check(!WholeBinary(1022), "a cut word");
    Check(WholeBinary(1024), "whole words");
}

static void BuiltData() {
    // One raw block and one LZ4 block ("abcd" + a match of 8 at distance 4).
    std::vector<u8> core;
    Put32(core, 0xCB10C183);
    Put32(core, 12);       // block size
    Put32(core, 24);       // unpacked size
    Put32(core, 0);
    core.resize(32);       // hash
    Put32(core, 12);       // raw
    const std::vector<u8> packed{0x44, 'a', 'b', 'c', 'd', 4, 0, 0x00};
    Put32(core, u32(packed.size()));
    for (const char c : std::string{"0123456789AB"}) {
        core.push_back(u8(c));
    }
    core.insert(core.end(), packed.begin(), packed.end());
    std::vector<u8> out;
    Check(DecodeCore(core, out) && std::string(out.begin(), out.end()) == "0123456789ABabcdabcdabcd",
          "DecodeCore");
    core.resize(core.size() - 2);
    Check(!DecodeCore(core, out), "DecodeCore accepted a truncated file");

    // 4 bytes of the base file from offset 2, then 3 new ones.
    const std::vector<u8> base{'b', 'a', 's', 'e', 'f', 'i', 'l', 'e'};
    std::vector<u8> patch;
    Put32(patch, 16);
    Put32(patch, 3);
    Put32(patch, 7);
    Put32(patch, 0x80000000u);
    Put32(patch, 2);
    Put32(patch, 4);
    Put32(patch, 0);
    patch.insert(patch.end(), {'n', 'e', 'w'});
    Check(ApplyPatch(base, patch, out) && std::string(out.begin(), out.end()) == "sefinew",
          "ApplyPatch");

    // A shader at an odd offset with its footer 5 bytes after the code.
    std::vector<u8> file{'x'};
    Put32(file, 0xBEEB03FF);
    Put32(file, 0xBF810000);
    file.resize(file.size() + 5);
    const char magic[] = "OrbShdr";
    file.insert(file.end(), magic, magic + 7);
    file.push_back(0);
    Put32(file, (8u << 8) | (1u << 2));
    Put32(file, 0);
    Put32(file, 0x55667788);
    Put32(file, 0x11223344);
    Put32(file, 0);
    std::vector<u32> code;
    const Location location{0, 1, 1, 8};
    Check(ExtractShader(file, location, 0x1122334455667788ull, code) && code.size() == 2 &&
              code[0] == 0xBEEB03FF && code[1] == 0xBF810000,
          "ExtractShader");
    Check(!ExtractShader(file, location, 1, code), "ExtractShader accepted another hash");

    ShaderIndex index;
    std::string error;
    Check(index.Parse("F 0 eboot.bin\r\nF 1 a b.core\nS 1f 1 0 16 8\nS 1f 6 1 32 4\n", error) &&
              index.Files().size() == 2 && index.Files()[1] == "a b.core" &&
              index.FindMain(0x1f) && index.FindMain(0x1f)->offset == 16 &&
              index.Find(0x1f, 6) && index.Find(0x1f, 6)->length == 4 && !index.Find(0x1f, 0),
          "ShaderIndex");
    Check(!index.Parse("S 1f 1 0 16 8\n", error), "ShaderIndex accepted a shader without a file");

    List list;
    Check(ParseList("H 1 280 7 5 01.81 8 0a0b\nV ab 1 3 0 00ff 0102\nP a0b1\n", list, error) &&
              list.binary_version == 8 && list.profile == std::vector<u8>{10, 11} &&
              list.variants.size() == 1 && list.variants[0].pgm_hash == 0xab &&
              list.variants[0].spv_hash == 0xff &&
              list.variants[0].spec == std::vector<u8>{1, 2} && list.pipeline_keys.size() == 1,
          "ParseList");
    Check(!ParseList("H 1 280 7 5 01.81 8 00\nV ab 1 3 0 00ff 012\n", list, error),
          "ParseList accepted half a byte");

    // gzip of "OWL\n" (python gzip.compress(b"OWL\n", mtime=0)).
    const std::vector<u8> gz{0x1f, 0x8b, 8,    0,    0,    0,    0,    0,    2,    0x0a, 0xf3,
                             0x0f, 0xf7, 0xe1, 0x02, 0x00, 0x55, 0x46, 0xd9, 0x37, 4,    0,
                             0,    0};
    Check(Gunzip(gz, out) && std::string(out.begin(), out.end()) == "OWL\n", "Gunzip");
}

static void GameData(const std::filesystem::path& ship, const std::filesystem::path& game,
                     const std::filesystem::path& dumps, size_t count) {
    std::vector<u8> text;
    Check(ReadWholeFile(ship / "ship-locations.tsv", text), "cannot read ship-locations.tsv");
    ShaderIndex index;
    std::string error;
    Check(index.Parse({reinterpret_cast<const char*>(text.data()), text.size()}, error),
          "ship-locations.tsv: " + error);
    std::vector<u8> packed, plain;
    List list;
    Check(ReadWholeFile(ship / "variants.list.gz", packed) && Gunzip(packed, plain),
          "cannot unpack variants.list.gz");
    Check(ParseList({reinterpret_cast<const char*>(plain.data()), plain.size()}, list, error),
          "variants.list.gz: " + error);
    for (const Variant& v : list.variants) {
        Check(index.FindMain(v.pgm_hash), "listed shader without a location");
    }
    std::printf("list: %zu variants, %zu pipelines; index: %zu shaders in %zu files\n",
                list.variants.size(), list.pipeline_keys.size(), index.Shaders().size(),
                index.Files().size());

    // (hash, copy shader) -> dump file. Names: <stage>_0x<hash>[_<perm>][.copy].bin
    std::map<std::pair<u64, bool>, std::filesystem::path> wanted;
    for (const auto& entry : std::filesystem::directory_iterator{dumps}) {
        const std::string name = entry.path().filename().string();
        const size_t at = name.find("_0x");
        if (at == std::string::npos || !name.ends_with(".bin") ||
            name.find(".fetch.") != std::string::npos || entry.file_size() == 0) {
            continue;
        }
        const u64 hash = std::strtoull(name.c_str() + at + 3, nullptr, 16);
        wanted.emplace(std::pair{hash, name.find(".copy.") != std::string::npos}, entry.path());
    }
    size_t compared = 0;
    std::set<u32> used;
    for (u32 file = 0; file < index.Files().size() && compared < count; ++file) {
        std::vector<u8> data;
        bool loaded = false;
        for (const auto& [hash, location] : index.Shaders()) {
            if (location.file != file || compared >= count) {
                continue;
            }
            const auto dump = wanted.find({hash, location.type == CopyShaderType});
            if (dump == wanted.end()) {
                continue;
            }
            if (!loaded) {
                const auto path = game / index.Files()[file];
                auto patch = path;
                patch += ".patch";
                if (!LoadGameFile(path, std::filesystem::exists(patch) ? patch : "", data)) {
                    Check(false, "cannot load " + index.Files()[file]);
                    break;
                }
                loaded = true;
                used.insert(file);
            }
            std::vector<u32> code;
            std::vector<u8> expected;
            Check(ExtractShader(data, location, hash, code),
                  "no shader where the index says: " + dump->second.filename().string());
            Check(ReadWholeFile(dump->second, expected) && expected.size() == code.size() * 4 &&
                      !std::memcmp(expected.data(), code.data(), expected.size()),
                  "differs from " + dump->second.filename().string());
            ++compared;
        }
    }
    Check(compared > 0, "no dump matched a listed shader");
    std::printf("compared %zu shaders from %zu game files with their dumps\n", compared,
                used.size());
}

int main(int argc, char** argv) {
    TopUpStamps();
    MemoryRules();
    RecipeClasses();
    BuiltData();
    if (argc > 1) {
        if (argc < 4) {
            std::printf("usage: %s [<ship folder> <game folder> <dump folder> [count]]\n", argv[0]);
            return 1;
        }
        const size_t count = argc > 4 ? std::strtoull(argv[4], nullptr, 10) : SIZE_MAX;
        GameData(argv[1], argv[2], argv[3], count);
    }
    std::printf(failures ? "FAIL: %d failures\n" : "OK\n", failures);
    return failures ? 1 : 0;
}
