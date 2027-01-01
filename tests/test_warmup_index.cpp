// SPDX-FileCopyrightText: Copyright 2026 OWL fork
// SPDX-License-Identifier: GPL-2.0-or-later
// Reader of the shader warm-up (vk_warmup_files). Without arguments: checks on built data.
//
//   warmup-index-test <ship folder> [<game folder> <dump folder> [count]]
//   warmup-index-test --streamed <ship folder> <game folder> [files]
//
// --streamed: every shader of the index is read from the game files both ways (the whole file, and
// only its blocks: ExtractShaders) and the two must agree; the game folder is only read.
// The ship folder holds ship-locations.tsv and variants.list.gz (warmup/ in the source tree).
// With a game folder and a folder of OWL shader dumps (GOW3_DUMP_SHADERS), every listed shader
// that has a dump is read from the game files and compared with it byte for byte.
// Failures print FAIL and exit 1: no assert(), which would open a dialog on Windows.

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <map>
#include <set>
#include <string>

#include "common/hash.h"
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
    // The small warm-up between "nothing" and the full one (report 235951: 8914 MiB free on a 16 GB PC).
    Check(SizeForCommit(8914) == WarmupSize::Small, "the reporter's 8.9 GB: the small warm-up, not nothing");
    Check(SizeForCommit(SmallCommitMiB - 1) == WarmupSize::Tiny && SizeForCommit(SmallCommitMiB) == WarmupSize::Small,
          "under the small warm-up's need: the pipelines the game used before, no more");
    Check(SizeForCommit(TinyCommitMiB) == WarmupSize::Tiny && SizeForCommit(TinyCommitMiB - 1) == WarmupSize::None &&
              SizeForCommit(0) == WarmupSize::None && TinyCommitMiB == GuestPoolMiB,
          "under the guest memory's size: nothing, as before");
    Check(TinyStopFor(8000) == 8000 - TinyKeepMiB && TinyStopFor(TinyCommitMiB) == TinyCommitMiB - TinyKeepMiB &&
              TinyStopFor(100) == 1,
          "the tiny warm-up may take 256 MiB");
    // Its reader: the budget is counted, free commit is the safety line with a job's slack. Run
    // fin7 (S5): 6,839 MiB free at the first record against a line of 6,976 ended it with nothing
    // kept, though the 240 MiB were the preload's own start and were back two seconds later.
    Check(!TinyReaderStops(0, 6839, 6976) && !TinyReaderStops(652, 6839, 6976) &&
              !TinyReaderStops(0, 6976 - SmallStopSlackMiB, 6976),
          "the tiny warm-up's reader goes on while the free commit is within a job's slack of its line");
    Check(TinyReaderStops(0, 6976 - SmallStopSlackMiB - 1, 6976) && TinyReaderStops(0, 0, 6976),
          "the tiny warm-up's reader stops when the free commit is well under its line");
    Check(!TinyReaderStops(TinyKeepPipelines - 1, 40000, 6976) && TinyReaderStops(TinyKeepPipelines, 40000, 6976) &&
              TinyKeepPipelines * 128 / 1000 == TinyKeepMiB,
          "the tiny warm-up's reader stops after the pipelines its 256 MiB pay for");
    Check(SizeForCommit(11999) == WarmupSize::Small && SizeForCommit(12000) == WarmupSize::Full &&
              SizeForCommit(40000) == WarmupSize::Full,
          "12000 MiB and more: the full warm-up, unchanged");
    Check(SmallStopCommitMiB == GuestPoolMiB + SmallGameMiB && SmallCommitMiB > SmallStopCommitMiB,
          "the small preload stops with the guest memory and the game's start still free");
    Check(!SmallPreloadStops(SmallStopCommitMiB) && SmallPreloadStops(SmallStopCommitMiB - 1) &&
              SmallPreloadStops(9000, 9500) && !SmallPreloadStops(9000, 9000),
          "the stop line");
    // While pipelines are being made, the memory they hold for a moment does not end the preload:
    // only a free commit SmallStopSlackMiB under the line does (F1: stopped after 129 pipelines
    // with 380 MiB still above the line).
    Check(!SmallPreloadStops(8132 - 1, 8132, true) && !SmallPreloadStops(8132 - SmallStopSlackMiB, 8132, true) &&
              SmallPreloadStops(8132 - SmallStopSlackMiB - 1, 8132, true) && SmallPreloadStops(0, 8132, true),
          "the stop line while pipelines are being made");
    // What the small warm-up does with a pipeline (the reporter's first start: nothing was used
    // before, so every pipeline is built for the disk, none is kept at random).
    const u64 keep_line = KeepLineFor(8914);
    Check(SmallStepFor(false, 8914, keep_line, SmallStopCommitMiB) == SmallStep::Fill &&
              SmallStepFor(false, SmallStopCommitMiB, keep_line, SmallStopCommitMiB) == SmallStep::Fill,
          "a pipeline the game never used is built for the disk, down to the stop line");
    Check(SmallStepFor(true, 8914, keep_line, SmallStopCommitMiB) == SmallStep::Keep &&
              SmallStepFor(true, keep_line, keep_line, SmallStopCommitMiB) == SmallStep::Keep,
          "a pipeline the game used before is kept, down to the keep line");
    Check(SmallStepFor(true, keep_line - 1, 8500, SmallStopCommitMiB) == SmallStep::Fill,
          "under the keep line a used pipeline is no longer kept, only built for the disk");
    Check(SmallStepFor(true, SmallStopCommitMiB - 1, keep_line, SmallStopCommitMiB) == SmallStep::Leave &&
              SmallStepFor(false, SmallStopCommitMiB - 1, keep_line, SmallStopCommitMiB) == SmallStep::Leave &&
              SmallStepFor(false, 0, keep_line, SmallStopCommitMiB) == SmallStep::Leave,
          "under the stop line nothing more is built");
    // The list of records that are on disk for a driver.
    {
        const u64 tag = 0x10de268400b46000ull;
        const std::string header = FilledHeader(tag);
        Check(header == "owl-filled 1 driver 10de268400b46000", "the list's first line names the driver");
        const std::string text = header + "\ng_0x6aa3e04e7797a4b6\r\nc_0x0000000000000012\n\ng_0x57e28bb352201a3f\ng_0x1234";
        const auto names = ParseFilled(text, tag);
        Check(names.size() == 4 && names[0] == "g_0x6aa3e04e7797a4b6" && names[1] == "c_0x0000000000000012" &&
                  names[2] == "g_0x57e28bb352201a3f" && names[3] == "g_0x1234",
              "the names of the list, line ends of either kind, an empty line skipped");
        Check(ParseFilled(text, tag + 1).empty(), "a list of another driver or driver version is empty");
        Check(ParseFilled("", tag).empty() && ParseFilled("g_0x6aa3e04e7797a4b6\n", tag).empty(),
              "no header: empty");
        Check(ParseFilled(header + "\nnot a name\ng_0x12 34\nx_0x12\n" + std::string(80, 'a') + "\n", tag).empty(),
              "lines that are not record names are skipped");
        Check(ParseFilled(header, tag).empty(), "a header alone: empty");
    }
    // The prepare pass: the small and the tiny warm-up, only where the game can be started again.
    Check(PrepareAllowed(WarmupSize::Small, true, false) && PrepareAllowed(WarmupSize::Tiny, true, false),
          "the small and the tiny warm-up may be a prepare pass");
    Check(!PrepareAllowed(WarmupSize::Full, true, false) && !PrepareAllowed(WarmupSize::None, true, false),
          "the full warm-up and no warm-up are never one");
    Check(!PrepareAllowed(WarmupSize::Small, false, false) && !PrepareAllowed(WarmupSize::Small, true, true),
          "not without a restart, not when it is switched off");
    Check(PrepareWanted(true, false, 13546, 0) && PrepareWanted(true, false, PrepareMinRecords, 0),
          "enough records are not on disk: a prepare pass");
    Check(!PrepareWanted(true, false, PrepareMinRecords - 1, 0) && !PrepareWanted(false, false, 13546, 0),
          "too few, or not allowed: none");
    Check(!PrepareWanted(true, true, 13546, 0), "never two prepare passes in a row");
    Check(!PrepareWanted(true, false, 900, 600) && PrepareWanted(true, false, 600 + PrepareMinRecords, 600),
          "what the last pass could not build does not ask for another one");
    Check(PrepareWanted(true, false, 0xffffffffu, 0xffffffffu - 100) == false, "no overflow at the top");
    // The floor a pass leaves.
    Check(PrepareFloor(46, 13500, false) == 46 && PrepareFloor(0, 13546, false) == 0,
          "a complete pass: what is still not listed");
    Check(PrepareFloor(4546, 9000, true) == 0, "stopped after real work: the next pass goes on");
    Check(PrepareFloor(13526, 20, true) == 13526 && PrepareFloor(13526, PrepareMinRecords - 1, true) == 13526,
          "stopped with next to nothing done: not again for the same");
    {
        bool after = false;
        u32 floor = 7;
        Check(PrepareState(true, 46) == "owl-prepare 1 after 1 floor 46\n", "the state line");
        Check(ParsePrepare(PrepareState(true, 46), after, floor) && after && floor == 46, "it reads back");
        Check(ParsePrepare("owl-prepare 1 after 0 floor 0\nmore", after, floor) && !after && floor == 0,
              "only the first line counts");
        after = true;
        floor = 9;
        Check(!ParsePrepare("", after, floor) && !ParsePrepare("owl-prepare 2 after 1 floor 3\n", after, floor) &&
                  !ParsePrepare("owl-prepare 1 after 2 floor 3\n", after, floor) &&
                  !ParsePrepare("owl-prepare 1 after 1 floor 3x\n", after, floor) && after && floor == 9,
              "anything else is no state and changes nothing");
    }
    // The player's note after a small warm-up names only what there is.
    Check(SmallNoteText(0, 13546, 0) == "13546 shaders are prepared on disk (a few ms each when the game needs them)",
          "a first start: everything on disk, nothing kept");
    Check(SmallNoteText(640, 9210, 3696) ==
              "640 shaders are ready (the ones you use most first), 9210 more are prepared on disk (a few ms each "
              "when the game needs them) and 3696 more are built when the game needs them, which can stutter the "
              "first time",
          "kept, on disk and left");
    Check(SmallNoteText(129, 0, 13417) == "129 shaders are ready (the ones you use most first) and 13417 more are "
                                          "built when the game needs them, which can stutter the first time",
          "the tiny warm-up: kept and left");
    Check(SmallNoteText(0, 0, 500) == "500 shaders are built when the game needs them, which can stutter the first time" &&
              SmallNoteText(0, 0, 0) == "no shader was prepared" &&
              SmallNoteText(7, 0, 0) == "7 shaders are ready (the ones you use most first)",
          "one part alone, and none");
    // The keep line (RAM5): one rule for the small and the full warm-up.
    Check(KeepLineFor(40000) == KeepCommitMiB && KeepLineFor(KeepCommitMiB + KeepBudgetMiB) == KeepCommitMiB,
          "plenty free: pipelines are kept down to 14000 MiB, as before");
    Check(KeepLineFor(13000) == 13000 - KeepBudgetMiB && KeepLineFor(12000) == 12000 - KeepBudgetMiB,
          "12000-14000 MiB free: the most used pipelines are kept (the full warm-up kept none there)");
    Check(KeepLineFor(8914) == 8914 - KeepBudgetMiB, "the reporter's 8.9 GB: 768 MiB of kept pipelines");
    Check(KeepLineFor(SmallCommitMiB) == SmallStopCommitMiB && KeepLineFor(0) == SmallStopCommitMiB,
          "never under the small warm-up's stop line");
    Check(KeepPipeline(13000, 40000, KeepRamMiB, KeepLineFor(13000)) &&
              !KeepPipeline(13000 - KeepBudgetMiB, 40000, KeepRamMiB, KeepLineFor(13000)),
          "13 GB free: keep until the budget is used");
    Check(!KeepPipeline(13000, 2000, KeepRamMiB, KeepLineFor(13000)), "the RAM rule holds under the new line");
    Check(CommitStoppedKeep(12300, 16414, KeepRamReserveMiB(32679), KeepLineFor(13000)) &&
              !CommitStoppedKeep(14000, 16414, KeepRamReserveMiB(32679), KeepLineFor(13000)),
          "the page file note follows the line");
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
    // The pack only takes commit the game leaves free (crash matrix cell C01: 28.6 GB committed at 4K
    // with the Best pack on a PC with 12.2 GB free, and 5 MiB of commit left for every program).
    Check(PackCommitRoomMiB(12000) == 12000 - PackCommitKeepMiB && PackCommitRoomMiB(3072) == 0 &&
              PackCommitRoomMiB(500) == 0,
          "the pack loads only what leaves the keep line free");
    Check(PackCommitGiveBackMiB(2000, 7000) == 0, "above the shed line nothing is given back");
    Check(PackCommitGiveBackMiB(1000, 7000) == PackCommitKeepMiB - 1000,
          "under the shed line the pack gives back what brings the keep line back");
    Check(PackCommitGiveBackMiB(5, 800) == 800, "never more than the pack holds");
    Check(PackCommitGiveBackMiB(1000, 0) == 0, "nothing resident: nothing to give back");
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

    // The top-up on a cache with its own numbering (run fin6: 892 of a played cache's 920 variants were
    // in the list's way, and 4,111 of 13,939 pipelines were left out): the cache's numbers win.
    {
        using enum TopUpPlace;
        Check(TopUpPlaceFor(1, std::nullopt, false, 5) == TopUpChoice{Same, 1},
              "a number that is free in the cache: the variant is written at the list's number");
        Check(TopUpPlaceFor(1, 1, false, 5) == TopUpChoice{Same, 1},
              "the cache has the variant at the list's number: nothing to do");
        Check(TopUpPlaceFor(1, 0, false, 5) == TopUpChoice{Elsewhere, 0} &&
                  TopUpPlaceFor(1, 0, true, 5) == TopUpChoice{Elsewhere, 0} &&
                  TopUpPlaceFor(0, 3, true, 5) == TopUpChoice{Elsewhere, 3},
              "the cache has the variant under another number: that number is used, nothing is written twice");
        Check(TopUpPlaceFor(0, std::nullopt, true, 5) == TopUpChoice{Fresh, 5},
              "the list's number holds another variant: the list's variant takes a new number");
    }
    // A cache that was never seeded (filled by a start in low memory mode) gets the list once.
    Check(IsLateSeed(false, false, false), "no stamp, not empty: late seed");
    Check(!IsLateSeed(true, false, false), "a stamped cache is never a late seed");
    Check(!IsLateSeed(false, true, false), "an interrupted first seed continues instead");
    Check(!IsLateSeed(false, false, true), "an empty cache gets the first seed");
    // A seeded cache that lost its pipeline records gets them again, but not at every start.
    using Vulkan::Warmup::IsOtherShaderVersion;
    using Vulkan::Warmup::IsRefill;
    Check(IsRefill(15, 19057, 0) && IsRefill(15, 19057, 1), "records gone: filled again");
    Check(!IsRefill(15, 19057, 2), "twice without lasting: left alone");
    Check(!IsRefill(18893, 19057, 0), "a full cache");
    Check(!IsRefill(0, 12, 0), "a short list is no measure");
    Check(IsOtherShaderVersion("list 00aa binary 7 game 01.81\n", "list 00aa binary 8 game 01.81\n"), "other version");
    Check(!IsOtherShaderVersion("list 00bb binary 8 game 01.81\n", "list 00aa binary 8 game 01.81\n"), "other list");
    Check(!IsOtherShaderVersion("", "list 00aa binary 8 game 01.81\n") &&
              !IsOtherShaderVersion("something else", "list 00aa binary 8 game 01.81\n"), "no stamp of ours");
}

// The seed's numbering against the rule of owl-1.4 d3c7e07, on model caches. A cache here is what
// the seed reads and writes: recipes by (program, number), and pipelines by their stages. Shader
// files are whole and the object-motion buffers exist in both rules (those checks did not change).
namespace {
struct ModelCache {
    struct Entry {
        u64 program;
        u32 number;
        std::vector<u8> recipe;
        bool operator==(const Entry&) const = default;
    };
    std::map<u64, Entry> variants;         ///< HashCombine(program, number) -> the variant
    std::set<std::vector<u64>> pipelines;  ///< each pipeline: its stages' hashes
    bool operator==(const ModelCache&) const = default;

    static u64 Stage(u64 program, u32 number) {
        return HashCombine(program, u64(number));
    }
    void Put(u64 program, u32 number, std::vector<u8> recipe) {
        variants[Stage(program, number)] = {program, number, std::move(recipe)};
    }
    const std::vector<u8>* At(u64 program, u32 number) const {
        const auto it = variants.find(Stage(program, number));
        return it == variants.end() ? nullptr : &it->second.recipe;
    }
    /// The lowest number under which the cache holds this recipe of the program.
    std::optional<u32> Held(u64 program, const std::vector<u8>& recipe) const {
        std::optional<u32> lowest;
        for (const auto& [stage, entry] : variants) {
            if (entry.program == program && entry.recipe == recipe &&
                (!lowest || entry.number < *lowest)) {
                lowest = entry.number;
            }
        }
        return lowest;
    }
    /// One above the program's highest number (what CheckCacheProfile gives the seed).
    size_t Next(u64 program) const {
        size_t next = 0;
        for (const auto& [stage, entry] : variants) {
            if (entry.program == program) {
                next = std::max<size_t>(next, entry.number + 1);
            }
        }
        return next;
    }
    /// The pipelines as (program, recipe) of each stage: what they draw, whatever the numbers.
    std::set<std::vector<std::pair<u64, std::vector<u8>>>> Drawn() const {
        std::set<std::vector<std::pair<u64, std::vector<u8>>>> out;
        for (const auto& pipeline : pipelines) {
            std::vector<std::pair<u64, std::vector<u8>>> stages;
            for (const u64 stage : pipeline) {
                const auto it = variants.find(stage);
                stages.emplace_back(it == variants.end() ? 0 : it->second.program,
                                    it == variants.end() ? std::vector<u8>{} : it->second.recipe);
            }
            out.insert(std::move(stages));
        }
        return out;
    }
};

struct ModelList {
    std::vector<Variant> variants;
    std::vector<std::vector<std::pair<u64, u32>>> pipelines; ///< stages as (program, list number)
    void Add(u64 program, u32 number, std::vector<u8> recipe) {
        Variant v{};
        v.pgm_hash = program;
        v.perm = number;
        v.spec = std::move(recipe);
        variants.push_back(std::move(v));
    }
};

/// owl-1.4 d3c7e07, RunShaderWarmup's top-up: a variant keeps the list's number; one whose number
/// holds another recipe in the cache, or whose recipe the cache has under another number, is
/// skipped ("++clashes; continue"), and so is every pipeline that needs it.
ModelCache SeedOwl14(ModelCache cache, const ModelList& list, u32& clashes) {
    std::set<u64> available;
    for (const Variant& v : list.variants) {
        const auto* at = cache.At(v.pgm_hash, v.perm);
        if (at ? *at != v.spec : cache.Held(v.pgm_hash, v.spec).has_value()) {
            ++clashes;
            continue;
        }
        if (!at) {
            cache.Put(v.pgm_hash, v.perm, v.spec);
        }
        available.insert(ModelCache::Stage(v.pgm_hash, v.perm));
    }
    for (const auto& pipeline : list.pipelines) {
        std::vector<u64> stages;
        bool complete = true;
        for (const auto& [program, number] : pipeline) {
            stages.push_back(ModelCache::Stage(program, number));
            complete &= available.contains(stages.back());
        }
        if (complete) {
            cache.pipelines.insert(std::move(stages));
        }
    }
    return cache;
}

/// This build: the seed's own TopUpNumbers decides each variant's number, the list's pipelines are
/// written with the stages it moved. `stop_after`: the game is closed (or the power goes) after
/// that many variants: nothing else is written, no pipeline and no stamp.
ModelCache SeedNow(ModelCache cache, const ModelList& list, TopUpNumbers& numbers,
                   size_t stop_after = SIZE_MAX) {
    std::map<u64, size_t> next; // per program, as next_permutation after CheckCacheProfile
    for (const Variant& v : list.variants) {
        next.try_emplace(v.pgm_hash, cache.Next(v.pgm_hash));
    }
    size_t written = 0;
    for (const Variant& v : list.variants) {
        if (written++ == stop_after) {
            return cache;
        }
        const u32 number = numbers
                               .Place(v, cache.At(v.pgm_hash, v.perm),
                                      cache.Held(v.pgm_hash, v.spec), next[v.pgm_hash])
                               .perm;
        if (!cache.At(v.pgm_hash, number)) {
            cache.Put(v.pgm_hash, number, v.spec);
        }
        next[v.pgm_hash] = std::max<size_t>(next[v.pgm_hash], number + 1);
    }
    for (const auto& pipeline : list.pipelines) {
        std::vector<u64> stages;
        for (const auto& [program, number] : pipeline) {
            const u64 stage = ModelCache::Stage(program, number);
            const auto to = numbers.moved.find(stage);
            stages.push_back(to == numbers.moved.end() ? stage : to->second);
        }
        cache.pipelines.insert(std::move(stages));
    }
    return cache;
}
} // namespace

static void TopUpAgainstOwl14() {
    // Two programs. A: a vertex shader with a plain recipe (number 0) and a motion-vector recipe
    // (number 1). B: a fragment shader with two recipes. Three pipelines.
    const u64 A = 0xa11ce, B = 0xb0b;
    const std::vector<u8> plain{1, 0}, motion{1, 1}, b0{7}, b1{8}, played{9, 9}, played2{9, 8};
    ModelList list;
    list.Add(A, 0, plain);
    list.Add(A, 1, motion);
    list.Add(B, 0, b0);
    list.Add(B, 1, b1);
    list.pipelines = {{{A, 0}, {B, 0}}, {{A, 1}, {B, 0}}, {{A, 1}, {B, 1}}};
    // The cache a seed from the list leaves: its variants at its numbers, its pipelines as they are.
    ModelCache whole;
    for (const Variant& v : list.variants) {
        whole.Put(v.pgm_hash, v.perm, v.spec);
    }
    for (const auto& pipeline : list.pipelines) {
        std::vector<u64> stages;
        for (const auto& [program, number] : pipeline) {
            stages.push_back(ModelCache::Stage(program, number));
        }
        whole.pipelines.insert(std::move(stages));
    }
    // How many of the list's 3 pipelines a cache can draw with the list's own recipes.
    const auto of_the_list = [&](const ModelCache& cache) {
        const auto drawn = cache.Drawn();
        size_t count = 0;
        for (const auto& pipeline : whole.Drawn()) {
            count += drawn.contains(pipeline);
        }
        return count;
    };

    // (a) A new cache. (The seed does not even ask TopUpNumbers then; asked, it changes nothing.)
    {
        u32 clashes = 0;
        TopUpNumbers numbers{list.variants};
        const ModelCache before = SeedOwl14({}, list, clashes);
        const ModelCache now = SeedNow({}, list, numbers);
        Check(before == whole && clashes == 0, "model: owl-1.4 seeds a new cache with the list as it is");
        Check(now == before, "a new cache: the same content as owl-1.4's seed");
        Check(numbers.moved.empty() && !numbers.elsewhere && !numbers.renumbered,
              "a new cache: every variant at the list's number");
    }
    // (b) A cache seeded from this list without the motion-vector shaders (no upscaler then): the
    // motion recipe and the two pipelines that need it are missing; the top-up adds them.
    ModelCache no_motion;
    no_motion.Put(A, 0, plain);
    no_motion.Put(B, 0, b0);
    no_motion.Put(B, 1, b1);
    no_motion.pipelines.insert({ModelCache::Stage(A, 0), ModelCache::Stage(B, 0)});
    {
        u32 clashes = 0;
        TopUpNumbers numbers{list.variants};
        const ModelCache before = SeedOwl14(no_motion, list, clashes);
        const ModelCache now = SeedNow(no_motion, list, numbers);
        Check(before == whole && clashes == 0, "model: owl-1.4's motion top-up completes the cache");
        Check(now == before, "the motion top-up: the same content as owl-1.4's");
        Check(numbers.moved.empty() && !numbers.elsewhere && !numbers.renumbered,
              "the motion top-up: every variant at the list's number");
    }
    // (c) The same cache after play: the game numbers a program's recipes as it meets them, so the
    // player's own recipes of A took numbers 1 (the list's number for the motion recipe) and 2.
    {
        ModelCache clashing = no_motion;
        clashing.Put(A, 1, played);
        clashing.Put(A, 2, played2);
        clashing.pipelines.insert({ModelCache::Stage(A, 1), ModelCache::Stage(B, 0)}); // the player's
        u32 clashes = 0;
        TopUpNumbers numbers{list.variants};
        const ModelCache before = SeedOwl14(clashing, list, clashes);
        const ModelCache now = SeedNow(clashing, list, numbers);
        // owl-1.4: the motion recipe is skipped and both pipelines that need it are left out: the
        // cache is as it was. Worse, the list's pipeline {A 1, B 0} has the same stage numbers as
        // the player's, so it could not be written at all without drawing the player's recipe.
        Check(clashes == 1 && before == clashing,
              "model: owl-1.4 skips the clashing variant and the 2 pipelines that need it");
        // Now: it is written under number 3 (above the cache's numbers, 0 to 2, and the list's, 0
        // and 1) and the two pipelines are written with that stage. Everything else is as owl-1.4
        // leaves it.
        Check(numbers.renumbered == 1 && numbers.elsewhere == 0 && numbers.moved.size() == 1 &&
                  numbers.moved.at(ModelCache::Stage(A, 1)) == ModelCache::Stage(A, 3),
              "a clashing number: the list's variant takes a number no variant of the cache has");
        ModelCache expected = before;
        expected.Put(A, 3, motion);
        expected.pipelines.insert({ModelCache::Stage(A, 3), ModelCache::Stage(B, 0)});
        expected.pipelines.insert({ModelCache::Stage(A, 3), ModelCache::Stage(B, 1)});
        Check(now == expected, "a clashing number: owl-1.4's content plus the skipped variant and its 2 pipelines");
        Check(*now.At(A, 1) == played && *now.At(A, 2) == played2 && now.pipelines.contains({ModelCache::Stage(A, 1), ModelCache::Stage(B, 0)}),
              "a clashing number: the player's variant and pipeline are untouched");
        Check(of_the_list(now) == 3 && of_the_list(before) == 1,
              "a clashing number: all 3 of the list's pipelines draw their own recipes (owl-1.4: 1 of 3)");
        // A second top-up of that cache changes nothing (the variant is found under its number here).
        TopUpNumbers again{list.variants};
        Check(SeedNow(now, list, again) == now && again.elsewhere == 1 && again.renumbered == 0,
              "a clashing number: running the top-up again writes nothing");
        // (d) The top-up is stopped after any number of variants (the window is closed, the power
        // goes): no stamp is written, so the next start tops up again. It finds what the first try
        // wrote under the numbers it was given and ends with the cache of a run that was not stopped.
        for (size_t stop = 0; stop <= list.variants.size(); ++stop) {
            TopUpNumbers first{list.variants}, second{list.variants};
            const ModelCache stopped = SeedNow(clashing, list, first, stop);
            Check(SeedNow(stopped, list, second) == now && second.renumbered + first.renumbered == 1,
                  "a top-up stopped after " + std::to_string(stop) + " variants: the next start finishes it");
        }
    }
    // (c2) A cache that play filled before any seed: it holds B's recipes in the order the game met
    // them (b1 first), the reverse of the list's.
    {
        ModelCache played_first;
        played_first.Put(B, 0, b1);
        u32 clashes = 0;
        TopUpNumbers numbers{list.variants};
        const ModelCache before = SeedOwl14(played_first, list, clashes);
        const ModelCache now = SeedNow(played_first, list, numbers);
        // owl-1.4: b0 (its number holds b1) and b1 (held under number 0) are both skipped, and all
        // three pipelines with them; only A's two variants are written.
        Check(clashes == 2 && before.variants.size() == 3 && before.pipelines.empty(),
              "model: owl-1.4 skips both of B's variants and every pipeline");
        Check(numbers.elsewhere == 1 && numbers.renumbered == 1 &&
                  numbers.moved.at(ModelCache::Stage(B, 1)) == ModelCache::Stage(B, 0) &&
                  numbers.moved.at(ModelCache::Stage(B, 0)) == ModelCache::Stage(B, 2),
              "a played cache: b1 is used where the cache has it, b0 takes a new number");
        for (const auto& [stage, entry] : before.variants) {
            Check(now.variants.contains(stage) && now.variants.at(stage) == entry,
                  "a played cache: every variant owl-1.4 writes is written the same");
        }
        Check(now.variants.size() == 4 && now.pipelines.size() == 3 && now.Drawn() == whole.Drawn() &&
                  of_the_list(before) == 0,
              "a played cache: the list's 3 pipelines are written and draw the list's recipes");
        for (const Variant& v : list.variants) {
            u32 copies = 0;
            for (const auto& [stage, entry] : now.variants) {
                copies += entry.program == v.pgm_hash && entry.recipe == v.spec;
            }
            Check(copies == 1, "a played cache: no recipe under two numbers");
        }
    }
}

static void PutBytes(std::vector<u8>& out, const std::string& text) {
    out.insert(out.end(), text.begin(), text.end());
}

/// An LZ4 sequence: `literals`, then (when `match`) a copy of `match` bytes from `distance` back.
static void PutLz4(std::vector<u8>& out, const std::string& literals, size_t distance = 0,
                   size_t match = 0) {
    const auto extend = [&](size_t value) {
        for (value -= 15; value >= 255; value -= 255) {
            out.push_back(255);
        }
        out.push_back(u8(value));
    };
    const size_t lit = literals.size(), mat = match ? match - 4 : 0;
    out.push_back(u8((std::min<size_t>(lit, 15) << 4) | std::min<size_t>(mat, 15)));
    if (lit >= 15) {
        extend(lit);
    }
    PutBytes(out, literals);
    if (match) {
        out.push_back(u8(distance));
        out.push_back(u8(distance >> 8));
        if (mat >= 15) {
            extend(mat);
        }
    }
}

/// A shader's code followed, `gap` bytes later, by its footer.
static std::string ShaderBytes(const std::string& code, u32 type, u64 hash, size_t gap) {
    std::vector<u8> out;
    PutBytes(out, code);
    out.resize(out.size() + gap, u8('.'));
    PutBytes(out, "OrbShdr");
    out.push_back(0);
    Put32(out, (u32(code.size()) << 8) | (type << 2));
    Put32(out, 0);
    Put32(out, u32(hash));
    Put32(out, u32(hash >> 32));
    Put32(out, 0);
    return std::string(out.begin(), out.end());
}

static void WriteFile(const std::filesystem::path& path, const std::vector<u8>& bytes) {
    std::ofstream out{path, std::ios::binary | std::ios::trunc};
    out.write(reinterpret_cast<const char*>(bytes.data()), std::streamsize(bytes.size()));
}

/// Both ways of reading `wanted` out of a file must give the same shaders.
static ExtractStats SameBothWays(const std::filesystem::path& file, const std::filesystem::path& patch,
                                 std::vector<WantedShader> wanted, size_t expect_found,
                                 const std::string& what) {
    std::vector<u8> data;
    const bool loaded = LoadGameFile(file, patch, data);
    ExtractStats stats;
    const bool streamed = ExtractShaders(file, patch, wanted, &stats);
    Check(loaded == streamed, what + ": one way reads the file, the other does not");
    size_t found = 0;
    for (const WantedShader& shader : wanted) {
        std::vector<u32> code;
        const bool whole = loaded && ExtractShader(data, shader.location, shader.hash, code);
        Check(whole == shader.found && (!whole || code == shader.code),
              what + ": the two ways differ for a shader");
        found += shader.found;
    }
    Check(found == expect_found, what + ": " + std::to_string(found) + " shaders found");
    return stats;
}

static void StreamedData() {
    const auto dir = std::filesystem::temp_directory_path() /
                     ("owl-warmup-index-" + std::to_string(std::chrono::steady_clock::now()
                                                               .time_since_epoch()
                                                               .count()));
    std::filesystem::create_directories(dir);
    // 4096 bytes a block (more than the footer search). Block 0: shader A (footer 3 bytes after the
    // code). Shader B's code crosses from block 1 into block 2, where its footer is. Block 3: stored
    // raw, shader C at its end with the footer in block 4. Block 5: shader D; when `chained` the
    // block starts with a copy out of block 4 (a block that needs the one before it).
    const u32 block = 4096;
    const auto build = [&](bool chained) {
        std::string plain(block * 6, '-');
        const auto place = [&](size_t at, const std::string& bytes) { plain.replace(at, bytes.size(), bytes); };
        place(5, ShaderBytes("AAAAaaaa", 1, 0xA1, 3));
        place(block * 2 - 10, ShaderBytes("BBBBbbbbBBBB", 0, 0xB2, 20));
        place(block * 3 + 4088, ShaderBytes("CCCCcccc", 6, 0xC3, 4));
        place(block * 5 + 10, ShaderBytes("DDDDdddd", 1, 0xD4, 0));
        if (chained) {
            // The first 8 bytes of block 5 repeat the last 8 of block 4.
            place(block * 5, plain.substr(block * 5 - 8, 8));
        }
        std::vector<u8> core;
        Put32(core, 0xCB10C183);
        Put32(core, block);
        Put32(core, u32(plain.size()));
        Put32(core, 0);
        core.resize(32);
        std::vector<std::vector<u8>> packed(6);
        for (size_t b = 0; b < 6; ++b) {
            const std::string bytes = plain.substr(b * block, block);
            if (b == 3) {
                PutBytes(packed[b], bytes); // stored
            } else if (b == 5 && chained) {
                PutLz4(packed[b], "", 8, 8);
                PutLz4(packed[b], bytes.substr(8));
            } else if (b == 1) {
                // Literals and a match inside the block: bytes 40..47 repeat bytes 32..39.
                std::string own = bytes;
                own.replace(40, 8, own.substr(32, 8));
                plain.replace(b * block, block, own);
                PutLz4(packed[b], own.substr(0, 40), 8, 8);
                PutLz4(packed[b], own.substr(48));
            } else {
                PutLz4(packed[b], bytes);
            }
            Put32(core, u32(packed[b].size()));
        }
        for (const auto& bytes : packed) {
            core.insert(core.end(), bytes.begin(), bytes.end());
        }
        return std::pair{core, plain};
    };
    const std::vector<WantedShader> all{{{0, 1, 5, 8}, 0xA1},
                                        {{0, 0, block * 2 - 10, 12}, 0xB2},
                                        {{0, 6, block * 3 + 4088, 8}, 0xC3},
                                        {{0, 1, block * 5 + 10, 8}, 0xD4},
                                        {{0, 1, 5, 8}, 0xEE},               // another hash: not found
                                        {{0, 1, block * 6 - 4, 8}, 0xA1}};  // past the end: not found
    {
        const auto [core, plain] = build(false);
        WriteFile(dir / "plain.core", core);
        std::vector<u8> out;
        Check(DecodeCore(core, out) && std::string(out.begin(), out.end()) == plain, "the built .core unpacks");
        const ExtractStats stats = SameBothWays(dir / "plain.core", "", all, 4, "blocks on their own");
        Check(!stats.chained && stats.blocks == 6, "every block holds a shader or a footer here");
        const ExtractStats one = SameBothWays(dir / "plain.core", "", {all[0]}, 1, "one shader");
        Check(!one.chained && one.blocks == 1 && one.file_bytes < core.size(),
              "one shader: one block is read, not the file");
        const ExtractStats late = SameBothWays(dir / "plain.core", "", {all[2]}, 1, "a footer in the next block");
        Check(late.blocks == 2, "the shader's block and the footer's");
        SameBothWays(dir / "plain.core", "", {}, 0, "nothing wanted");

        // The same file as a base and a patch. The base lacks 4 bytes and differs in bytes 40..99:
        // the result takes 0..9 from the base, 10..99 from the patch's new data (the header and the
        // block table are in there), and the rest from the base, 4 bytes earlier.
        std::vector<u8> base = core, patch;
        for (size_t i = 40; i < 100; ++i) {
            base[i] ^= 0x5a;
        }
        base.erase(base.begin() + 10, base.begin() + 14);
        Put32(patch, 0);
        Put32(patch, 90);
        Put32(patch, u32(core.size()));
        Put32(patch, 0x80000000u);
        Put32(patch, 0);
        Put32(patch, 10);
        Put32(patch, 0);
        Put32(patch, 0x80000000u | 100);
        Put32(patch, 96);
        patch.insert(patch.end(), core.begin() + 10, core.begin() + 100);
        WriteFile(dir / "base.core", base);
        WriteFile(dir / "base.core.patch", patch);
        std::vector<u8> patched;
        Check(ApplyPatch(base, patch, patched) && patched == core, "the built patch gives the file back");
        SameBothWays(dir / "base.core", dir / "base.core.patch", all, 4, "a patched file");
        patch.resize(patch.size() - 1);
        WriteFile(dir / "bad.core.patch", patch);
        SameBothWays(dir / "base.core", dir / "bad.core.patch", all, 0, "a damaged patch");
        SameBothWays(dir / "missing.core", "", all, 0, "a missing file");

        std::vector<u8> cut = core;
        cut.resize(cut.size() - 30);
        WriteFile(dir / "cut.core", cut);
        std::vector<WantedShader> first{all[0]};
        Check(ExtractShaders(dir / "cut.core", "", first) && first[0].found,
              "a file cut after the blocks that are needed still gives its shader");
        std::vector<WantedShader> last{all[3]};
        Check(!ExtractShaders(dir / "cut.core", "", last), "a cut block is refused");
    }
    {
        const auto [core, plain] = build(true);
        WriteFile(dir / "chained.core", core);
        std::vector<u8> out;
        Check(DecodeCore(core, out) && std::string(out.begin(), out.end()) == plain, "the chained .core unpacks");
        const ExtractStats stats = SameBothWays(dir / "chained.core", "", {all[3]}, 1, "a block that needs the one before");
        Check(stats.chained, "the chained block was noticed and the file unpacked in order");
        const ExtractStats near = SameBothWays(dir / "chained.core", "", all, 4, "chained, every block wanted");
        Check(!near.chained, "blocks read one after the other keep their history");
    }
    {
        // A file that is not a .core (eboot.bin): read where the shaders are.
        std::vector<u8> raw(9000, u8('#'));
        const std::string shader = ShaderBytes("EEEEeeee", 1, 0xE5, 7);
        std::copy(shader.begin(), shader.end(), raw.begin() + 5123);
        WriteFile(dir / "eboot.bin", raw);
        const ExtractStats stats =
            SameBothWays(dir / "eboot.bin", "", {{{0, 1, 5123, 8}, 0xE5}, {{0, 1, 0, 8}, 0xE5}}, 1, "a plain file");
        Check(stats.file_bytes < raw.size(), "a plain file is not read whole");
    }
    std::error_code error;
    std::filesystem::remove_all(dir, error);
}

/// Every shader of the index, read from the game files both ways.
static void StreamedGameData(const std::filesystem::path& ship, const std::filesystem::path& game,
                             size_t max_files) {
    std::vector<u8> text;
    ShaderIndex index;
    std::string error;
    Check(ReadWholeFile(ship / "ship-locations.tsv", text) &&
              index.Parse({reinterpret_cast<const char*>(text.data()), text.size()}, error),
          "ship-locations.tsv: " + error);
    std::map<u32, std::vector<WantedShader>> by_file;
    for (const auto& [hash, location] : index.Shaders()) {
        by_file[location.file].push_back({location, hash});
    }
    size_t files = 0, shaders = 0, found = 0, differ = 0, chained = 0;
    u64 bytes = 0, whole_bytes = 0, blocks = 0;
    double whole_s = 0, streamed_s = 0;
    for (auto& [file, wanted] : by_file) {
        if (files >= max_files) {
            break;
        }
        const auto path = game / index.Files()[file];
        auto patch = path;
        patch += ".patch";
        const std::filesystem::path patch_path = std::filesystem::exists(patch) ? patch : "";
        auto started = std::chrono::steady_clock::now();
        ExtractStats stats;
        const bool streamed = ExtractShaders(path, patch_path, wanted, &stats);
        streamed_s += std::chrono::duration<double>(std::chrono::steady_clock::now() - started).count();
        started = std::chrono::steady_clock::now();
        std::vector<u8> data;
        const bool loaded = LoadGameFile(path, patch_path, data);
        whole_s += std::chrono::duration<double>(std::chrono::steady_clock::now() - started).count();
        Check(loaded && streamed, "cannot read " + index.Files()[file]);
        for (const WantedShader& shader : wanted) {
            std::vector<u32> code;
            const bool whole = loaded && ExtractShader(data, shader.location, shader.hash, code);
            differ += whole != shader.found || (whole && code != shader.code);
            found += shader.found;
        }
        ++files;
        shaders += wanted.size();
        bytes += stats.file_bytes;
        blocks += stats.blocks;
        chained += stats.chained;
        std::error_code ec;
        whole_bytes += std::filesystem::file_size(path, ec);
    }
    Check(differ == 0, std::to_string(differ) + " shaders differ between the two ways");
    Check(found == shaders, std::to_string(shaders - found) + " shaders of the index were not found");
    std::printf("streamed: %zu files, %zu shaders, %zu found, %zu differ; read %llu MiB in %.1f s (%llu "
                "blocks, %zu files unpacked from their start) against %llu MiB in %.1f s whole\n",
                files, shaders, found, differ, static_cast<unsigned long long>(bytes >> 20), streamed_s,
                static_cast<unsigned long long>(blocks), chained,
                static_cast<unsigned long long>(whole_bytes >> 20), whole_s);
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
    TopUpAgainstOwl14();
    MemoryRules();
    RecipeClasses();
    BuiltData();
    StreamedData();
    if (argc > 1 && !std::strcmp(argv[1], "--streamed")) {
        if (argc < 4) {
            std::printf("usage: %s --streamed <ship folder> <game folder> [files]\n", argv[0]);
            return 1;
        }
        StreamedGameData(argv[2], argv[3], argc > 4 ? std::strtoull(argv[4], nullptr, 10) : SIZE_MAX);
    } else if (argc > 1) {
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
