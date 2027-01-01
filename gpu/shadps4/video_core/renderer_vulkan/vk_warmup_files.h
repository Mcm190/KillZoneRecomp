// SPDX-FileCopyrightText: Copyright 2026 OWL fork
// SPDX-License-Identifier: GPL-2.0-or-later
// gow3: files of the first-run shader warm-up. The warm-up itself, and the idea of rebuilding
// the shaders from the player's own game files, are Mevlock's work
// (https://github.com/Mevlock/uncharted_pc-dev, GPL-2.0-or-later).
//
// Nothing here needs the GPU or the game: the list that ships with the port, the index of where
// its shaders are in the game files, and reading them from there (tests/test_warmup_index.cpp).

#pragma once

#include <algorithm>
#include <filesystem>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

#include "common/types.h"

namespace Vulkan::Warmup {

/// Footer type of a geometry shader's copy shader; it has the same hash as its geometry shader.
constexpr u32 CopyShaderType = 6;

struct Location {
    u32 file;   ///< index into ShaderIndex::Files
    u32 type;   ///< type field of the shader's footer
    u64 offset; ///< start of the code in the patched, decompressed file
    u32 length; ///< bytes of code
};

/// ship-locations.tsv: hashes, offsets and lengths only, no shader code.
class ShaderIndex {
public:
    bool Parse(std::string_view text, std::string& error);
    /// The shader with this hash and footer type, or null.
    const Location* Find(u64 hash, u32 type) const;
    /// The shader with this hash that is not a copy shader, or null.
    const Location* FindMain(u64 hash) const;
    /// Paths relative to the game folder.
    const std::vector<std::string>& Files() const {
        return files;
    }
    const std::unordered_multimap<u64, Location>& Shaders() const {
        return shaders;
    }

private:
    std::vector<std::string> files;
    std::unordered_multimap<u64, Location> shaders;
};

/// One compiled shader variant of variants.list.
struct Variant {
    u64 pgm_hash;
    u32 hw_stage;
    u32 sw_stage;
    u32 perm;
    u64 spv_hash;         ///< XXH3 of the SPIR-V of the cache the list was made from
    std::vector<u8> spec; ///< StageSpecialization::Serialize
};

struct List {
    u32 version{};
    u32 runtime_info_size{};
    u32 meta_version{};
    u32 key_version{};
    std::string game_version;
    /// Shader binary version and GPU profile (the bytes of Shader::Profile) of the cache the
    /// list was made from: its SPIR-V hashes can only be checked on the same ones.
    u32 binary_version{};
    std::vector<u8> profile;
    std::vector<Variant> variants;
    std::vector<std::vector<u8>> pipeline_keys; ///< .key blobs as they are
};

bool ParseList(std::string_view text, List& out, std::string& error);

bool ReadWholeFile(const std::filesystem::path& path, std::vector<u8>& out);
/// A .gz file's contents (one member).
bool Gunzip(std::span<const u8> in, std::vector<u8>& out);

/// What a pipeline recipe of the list becomes on this GPU. The recipe holds the game's own formats
/// (depth, colour) and shader hashes, never Vulkan formats of the GPU that recorded it: those are
/// resolved when the pipeline is built here. Two things depend on the GPU: a stage whose shader
/// could not be rebuilt (another driver may refuse it), and a vertex layout, which a GPU without
/// dynamic vertex input must find in the key. Such recipes are skipped, never built wrong.
enum class RecipeUse { Write, MissingStage, NeedsVertexLayout };
RecipeUse ClassifyRecipe(bool all_stages_available, bool has_vertex_attributes,
                         bool dynamic_vertex_input);

/// The warm-up's memory rules (MiB), pure so they can be tested. The game needs, after the warm-up,
/// its guest memory (5632 MiB of commit, charged when the runtime starts) plus its own and the
/// driver's memory in a level (about 4-8 GiB), and the RAM to hold them.
inline constexpr u64 LowCommitMiB = 12000;  ///< less free commit than this: no full warm-up (the small one, below)
inline constexpr u64 KeepCommitMiB = 14000; ///< preloaded pipelines stay alive while more is free
inline constexpr u64 KeepRamMiB = 2500;     ///< ... and more free RAM than this (below it Windows would page)
bool IsLowCommit(u64 free_commit_mib);
/// The small warm-up (1.4, owl-tools/research/RAM5-14.md): with less free commit than LowCommitMiB the
/// warm-up used to be skipped whole (a 16 GB PC with 8.9 GB free: 116 waits for a compile in a session).
/// It now still seeds the cache and preloads pipelines, the ones the player used most first, a batch
/// (SmallBatch) at a time, keeps them alive and stops once the free commit is under its line
/// (KeepLineFor, never under SmallStopCommitMiB: the game's guest memory, GuestPoolMiB, plus
/// SmallGameMiB for the start of the game). With less free than SmallCommitMiB (the stop line plus room
/// for a first batch) nothing runs, as before.
/// Its first form built into the driver's cache only and kept nothing: measured, that took 0.6 GiB and
/// saved no wait (641 waits against 632 without a warm-up), because the game then restored each
/// pipeline it needed from its binaries, 2 MiB more each. A kept pipeline made from its shaders holds
/// 0.13 MiB (13,558 kept: 1,701 MiB), so keeping the most used ones is the cheaper way.
/// Its second form kept whatever it built until the line: a first start (no use file yet) kept the
/// first 129 of the store and left 13,417 for the game to compile, the reporter's case unchanged.
/// Now (SmallStepFor): the pipelines the game used before are kept, down to the keep line; every
/// other one is built once so that its binaries are on disk and in the driver's cache (the game
/// then makes it in about a millisecond, from its shaders, where the reporter's PC compiled 427 ms
/// each), down to the stop line. What is on disk is written to a list (ParseFilled), so a later
/// start does not read those records again and goes on where this one stopped.
inline constexpr u64 GuestPoolMiB = 5632;
inline constexpr u64 SmallGameMiB = 2500;
inline constexpr u64 SmallStopCommitMiB = GuestPoolMiB + SmallGameMiB; ///< 8132
inline constexpr u64 SmallCommitMiB = SmallStopCommitMiB + 368;        ///< 8500
inline constexpr u32 SmallBatch = 64;
/// What the small warm-up does with one pipeline of the store. Keep: built and kept ready (one the
/// game used before, `used_before`, while the free commit is above `keep_line_mib`). Fill: built
/// so its binaries are on disk, then dropped. Leave: not built (the free commit is under
/// `stop_mib`): a later start or the game makes it.
enum class SmallStep { Keep, Fill, Leave };
SmallStep SmallStepFor(bool used_before, u64 free_commit_mib, u64 keep_line_mib, u64 stop_mib);
/// A pipeline that is being made takes memory for a moment (six threads: about 300 MiB on the test
/// PC, which ended a preload after 129 pipelines with 380 MiB still above its line). While
/// pipelines are being made the preload therefore stops only this far under its line; at the line
/// itself it stops once they are done (SmallPreloadStops, `building`).
inline constexpr u64 SmallStopSlackMiB = 384;
/// Under SmallCommitMiB there was no warm-up at all. Now, down to TinyCommitMiB (the guest memory
/// alone), the pipelines the game used before are still preloaded and kept (Tiny): no seed, nothing
/// else, and at most TinyKeepMiB of commit (2,000 pipelines made from their shaders). The game makes
/// these pipelines anyway, and restored from their binaries one by one in a level each holds 2 MiB
/// more than a kept one, so this preload takes less memory than doing nothing.
inline constexpr u64 TinyCommitMiB = GuestPoolMiB; ///< 5632
inline constexpr u64 TinyKeepMiB = 256;
/// TinyKeepMiB as a number of pipelines (0.128 MiB each, made from their shaders): the tiny
/// warm-up's budget is counted, the most used first.
inline constexpr u32 TinyKeepPipelines = 2000;
enum class WarmupSize { None, Tiny, Small, Full };
WarmupSize SizeForCommit(u64 free_commit_mib);
/// The tiny warm-up's stop line: TinyKeepMiB under what is free when it is chosen.
u64 TinyStopFor(u64 free_commit_mib);
/// Whether the tiny warm-up's reader reads no more; `read`: the records it has read (each one a
/// kept pipeline). Its budget is that count. Free commit is the safety line only, with a job's
/// slack (SmallPreloadStops, `building`): the start of a preload holds about 240 MiB for a moment
/// (the shipped list, the store's index), which put the free commit 137 MiB under the line at the
/// first record and ended every tiny warm-up there with nothing kept (run fin7, S5: 6,839 MiB free
/// against a line of 6,976, and 7,085 two seconds later).
bool TinyReaderStops(u32 read, u64 free_commit_mib, u64 stop_mib);
/// What the kept pipelines may take of the free commit on a PC that does not have KeepCommitMiB free
/// after them: 768 MiB, about 6,000 pipelines made from their shaders (the most used ones first).
inline constexpr u64 KeepBudgetMiB = 768;
/// The free commit (MiB) down to which the preload keeps pipelines alive, from the free commit when
/// the warm-up is chosen: KeepCommitMiB with plenty free (as before), else KeepBudgetMiB under what is
/// free now, never under SmallStopCommitMiB. One rule for the small and the full warm-up: between
/// 12000 and 14000 MiB free the full warm-up kept nothing at all.
u64 KeepLineFor(u64 free_commit_mib);
/// Whether the small preload has to stop with this much free commit (`stop_mib`: its stop line;
/// `building`: pipelines are being made now, SmallStopSlackMiB).
bool SmallPreloadStops(u64 free_commit_mib, u64 stop_mib = SmallStopCommitMiB, bool building = false);
/// The list of the store's pipeline records whose pipeline is on disk for this GPU and driver
/// ("owl-pipeline-filled.txt" in the cache folder): a first line FilledHeader, then a record name a
/// line. A list of another driver (`driver_tag`: PipelineFallback::DriverTag) is empty: its files
/// are not given to this one.
std::string FilledHeader(u64 driver_tag);
std::vector<std::string> ParseFilled(std::string_view text, u64 driver_tag);
/// The middle of the player's note after a small warm-up: how many pipelines ("shaders" to the
/// player) are ready, how many more are on disk and how many were left, without the ones that are 0.
std::string SmallNoteText(u32 kept, u32 on_disk, u32 left);

/// The prepare pass (RAM5). With less free commit than the full warm-up needs, a start first builds
/// for the disk every pipeline that is not there yet and does nothing else: it keeps none and never
/// takes the game's guest memory, so it may build down to PrepareStopCommitMiB, and all it took goes
/// back to Windows when it ends. The game is then started again (runtime_restart: the launcher or
/// the start script) and finds its pipelines on disk. Never two prepare passes in a row.
inline constexpr u64 PrepareStopCommitMiB = 2048; ///< the prepare pass builds no more under this
inline constexpr u32 PrepareMinRecords = 512;     ///< fewer pipelines to build: no prepare pass
/// Whether a start may be a prepare pass at all: the small or the tiny warm-up, and something that
/// starts the game again. `switched_off`: GOW3_WARMUP_PREPARE=0.
bool PrepareAllowed(WarmupSize size, bool can_restart, bool switched_off);
/// Whether it is one. `after_prepare`: the start before this one was a prepare pass. `unlisted`: the
/// records whose pipeline is not known to be on disk and that the game did not use before (what the
/// game built itself is on disk, and every warm-up reads what the game used). `floor`: how many of
/// them the last prepare pass could not put there (records of the other soft shadow setting, for
/// one: they would otherwise ask for a prepare pass on every second start).
bool PrepareWanted(bool allowed, bool after_prepare, u32 unlisted, u32 floor);
/// The floor a prepare pass leaves: the records that are still unlisted after it, or 0 when it
/// stopped for memory after real work (the next one goes on from there).
u32 PrepareFloor(u32 unlisted_after, u32 put_on_disk, bool stopped);
/// The prepare pass's state (owl-prepare.txt in the cache folder), one line.
std::string PrepareState(bool after_prepare, u32 floor);
bool ParsePrepare(std::string_view text, bool& after_prepare, u32& floor);
/// The free RAM the preload leaves for the game in a level: a quarter of the PC's RAM, at least
/// KeepRamMiB and at most 8 GiB (32 GB PC: 7965 MiB); a selected texture pack, which loads after the
/// preload, adds its expected residency (`pack_ram_mib`) so the preload leaves room for it, up to 5/8 of the RAM.
/// A player's 32 GB PC with an RTX 5090 kept
/// pipelines down to the old 2500 MiB floor (2 MiB each there) and played with 2.4 GB free.
u64 KeepRamReserveMiB(u64 total_ram_mib, u64 pack_ram_mib = 0);
/// RAM (MiB) a selected texture pack is expected to hold once the game runs, from its index entries:
/// 4K with the "Best" pack (18,629 entries) kept 5.2 GB resident (RTX 4090 test PC); at most 6 GiB.
inline constexpr u64 PackRamKiBPerEntry = 286, PackRamMaxMiB = 6144;
u64 PackExpectedRamMiB(u64 index_entries);
bool KeepPipeline(u64 free_commit_mib, u64 free_ram_mib, u64 ram_reserve_mib = KeepRamMiB,
                  u64 keep_line_mib = KeepCommitMiB);
/// After a preload that stopped keeping: whether Windows' commit limit (RAM + page file), not the free
/// RAM, stopped it (free commit near KeepCommitMiB while the RAM is well above its reserve), so the
/// player's note names the page file instead of telling them RAM is tight with 16 GB free.
bool CommitStoppedKeep(u64 free_commit_mib, u64 free_ram_mib, u64 ram_reserve_mib,
                       u64 keep_line_mib = KeepCommitMiB);
/// Warm-up threads for the free RAM: each building pipeline holds driver memory.
u32 ThreadsForRam(u64 free_ram_mib, u32 wanted);
/// Whether the texture pack may read and upload more images with this much free RAM (MiB): each load
/// holds the file and a staging copy in system memory. Stops under PackStopRamMiB and starts again
/// above PackResumeRamMiB (`loading` is the current state), so it does not flip every second.
inline constexpr u64 PackStopRamMiB = 2560, PackResumeRamMiB = 3584;
bool PackMayLoad(u64 free_ram_mib, bool loading);

/// gow3 (RAM5): the texture pack and commit. Video memory is commit on Windows (NVIDIA: 1,024 MiB of
/// device memory = +1,026 MiB of the process's private commit), so every pack image is taken from
/// what the game itself can still commit. The pack went by video memory and free RAM alone: at 4K
/// with the Best pack the game committed 28.6 GB on a PC that had 12.2 free (crash matrix cell C01).
/// Windows grew the page file by 36 GB and the PC's free commit fell to 5 MiB, for every program;
/// where the page file cannot grow, the game's own allocations fail instead. The pack now only
/// takes commit the game leaves free: it loads while more than PackCommitKeepMiB stays free after
/// the load, and when less than PackCommitShedMiB is free it gives images back, least recently used
/// first, until PackCommitKeepMiB is free again (the game shows its own texture meanwhile).
inline constexpr u64 PackCommitKeepMiB = 3072, PackCommitShedMiB = 1536;
/// MiB the pack may still load with this much commit free.
constexpr u64 PackCommitRoomMiB(u64 free_commit_mib, u64 keep_mib = PackCommitKeepMiB) {
    return free_commit_mib > keep_mib ? free_commit_mib - keep_mib : 0;
}
/// MiB the pack gives back now, of the `resident_mib` it holds; 0 = nothing to do.
constexpr u64 PackCommitGiveBackMiB(u64 free_commit_mib, u64 resident_mib,
                                    u64 keep_mib = PackCommitKeepMiB,
                                    u64 shed_mib = PackCommitShedMiB) {
    if (free_commit_mib >= shed_mib || keep_mib <= free_commit_mib) {
        return 0;
    }
    return std::min(resident_mib, keep_mib - free_commit_mib);
}

/// Which pipelines the player's game used (owl-pipeline-use.txt in the pipeline cache folder): one line
/// "<record name> [sessions]" per pipeline; a session appends a pipeline's name once, the first time it
/// is drawn with. Read most used first (sessions, then name); names that are not record names
/// ("g_0x" / "c_0x" and 16 hex digits) are dropped.
using PipelineUses = std::vector<std::pair<std::string, u32>>;
PipelineUses ParseUses(std::string_view text);
/// The compacted file text: at most `max_names` lines, most used first.
std::string FormatUses(const PipelineUses& uses, size_t max_names);
inline constexpr size_t MaxUseNames = 32768;

/// Whether a cache stamped `old_stamp` ("list <hash> binary <n> game <version>") was seeded by an
/// older or newer list than `stamp` for the same build and game: the cache then only needs the
/// recipes it lacks. Another build or game, or a stamp that is not one of ours, is not.
bool IsTopUp(std::string_view old_stamp, std::string_view stamp);
/// A "late seed": the cache holds shaders or pipelines but has no stamp, so it was never seeded (a
/// start in low memory mode, which seeds nothing, filled it while the player played; or it is from
/// before the seed existed). The list is then added to it the way a top-up is, once.
bool IsLateSeed(bool stamped, bool interrupted, bool empty);
/// A "refill": the stamp says this list is in the cache, but most of its pipeline records are gone (a
/// start with a compatibility switch that gives records another version removes the ones it cannot
/// read). Without it the warm-up stayed empty for good and the game read its shaders from disk in the
/// middle of play. `attempts`: refills in a row that did not last; after two it is left alone.
bool IsRefill(size_t cached_pipelines, size_t list_pipelines, unsigned attempts);
/// Whether a cache stamped `old_stamp` holds the shaders of another shader version: none of them can
/// be read any more, so it starts afresh.
bool IsOtherShaderVersion(std::string_view old_stamp, std::string_view stamp);

/// Where a variant of the shipped list goes in a cache that has variants of its own (the late seed
/// and the top-up). The game numbers a program's variants in the order it meets them and the list
/// has its own numbers, so a cache that play filled holds the list's variants under other numbers,
/// and other variants at the list's numbers: 892 of the 920 variants of a cache one chapter had
/// filled (run fin6), and the seed, which left those alone, wrote 9,824 of the list's 13,939
/// pipelines. The cache's numbers win: they are the ones the game asks for.
enum class TopUpPlace {
    Same,      ///< at the list's number: free in the cache, or the cache has this variant there
    Elsewhere, ///< the cache has it under another number: nothing is written, that number is used
    Fresh,     ///< the list's number holds another variant: it is written under a new number
};
struct TopUpChoice {
    TopUpPlace place;
    u32 perm; ///< the variant's number in the cache
    bool operator==(const TopUpChoice&) const = default;
};
/// `held`: the number under which the cache holds this variant, if it does; `number_taken`: the
/// cache holds another variant at `list_perm`; `fresh`: a number that no variant of the program
/// has, in the cache or in the list.
TopUpChoice TopUpPlaceFor(u32 list_perm, std::optional<u32> held, bool number_taken, u32 fresh);
/// The numbers a top-up gives the list's variants: TopUpPlaceFor for each, in the list's order, with
/// the bookkeeping between them. The seed uses it, and tests/test_warmup_index.cpp compares it with
/// the rule it replaced (a variant whose number or recipe the cache had elsewhere was skipped).
class TopUpNumbers {
public:
    explicit TopUpNumbers(std::span<const Variant> list);
    /// `at`: the recipe the cache holds at the variant's number in the list, or null; `held`: the
    /// number under which the cache holds this recipe, if it does; `next`: the program's next free
    /// number in the cache, one above the highest on disk (PipelineCache::CheckCacheProfile sets it
    /// before the seed reads the list), which a fresh number takes.
    TopUpChoice Place(const Variant& v, const std::vector<u8>* at, std::optional<u32> held,
                      size_t& next);
    /// The list's stage (HashCombine of program and number) -> the stage in this cache, for every
    /// variant whose number differs: the list's pipelines are written with these.
    std::unordered_map<u64, u64> moved;
    u32 elsewhere = 0;  ///< variants the cache holds under another number
    u32 renumbered = 0; ///< variants written under a new number

private:
    std::unordered_map<u64, u32> list_next; ///< program -> the first number above the list's
};

/// Whether a cache seeded for `stamp` still lacks the list's motion-vector shaders. They can only be
/// built while the object-motion buffers exist (an upscaler or frame generation is on), so a cache
/// seeded without them gets them once, at the first start that has the buffers: `motion_stamp` is
/// the stamp they were last added for (empty: never), `buffers` whether they exist now.
bool NeedsMotionTopUp(std::string_view stamp, std::string_view motion_stamp, bool buffers);
/// Whether a .spv file of `bytes` can be a whole shader: SPIR-V's five header words at least, and
/// whole words. A top-up takes "the cache holds this shader" from the file's name and size and
/// does not read it (block b21: opening the 10725 files of a cache took 46 s on a busy PC).
constexpr bool WholeBinary(u64 bytes) {
    return bytes >= 5 * sizeof(u32) && bytes % sizeof(u32) == 0;
}
/// A .core.patch applied to the compressed .core (same rules as scripts/dlc_keys.py).
bool ApplyPatch(std::span<const u8> base, std::span<const u8> patch, std::vector<u8>& out);
/// A Decima .core file's LZ4 blocks.
bool DecodeCore(std::span<const u8> in, std::vector<u8>& out);
/// The bytes the game sees of one file: patch applied, .core unpacked. Either path may be
/// empty; a patch without its base file fails.
bool LoadGameFile(const std::filesystem::path& file, const std::filesystem::path& patch,
                  std::vector<u8>& out);
/// Copies a shader's code out of a loaded file and checks the footer that follows it.
bool ExtractShader(std::span<const u8> data, const Location& location, u64 hash,
                   std::vector<u32>& code);

/// One shader wanted from a game file, and its code once ExtractShaders has found it.
struct WantedShader {
    Location location;
    u64 hash;
    std::vector<u32> code{};
    bool found = false;
};
/// What ExtractShaders read, for the log and the tests.
struct ExtractStats {
    u64 file_bytes = 0;   ///< read from the game file and its patch
    u64 blocks = 0;       ///< .core blocks unpacked
    bool chained = false; ///< a block needed the one before it: unpacked from the start of the file
};
/// The wanted shaders of one game file, with the results of LoadGameFile + ExtractShader but without
/// holding the file: the patch is applied a piece at a time and only the .core blocks that hold a
/// wanted shader (or the footer after it) are read and unpacked. The game's blocks unpack on their
/// own; one that needs the block before it is noticed (its back reference leaves the block) and the
/// file is then unpacked in order from its start, a block at a time. The seed used to hold whole
/// files (the largest: 532 MiB packed and 955 MiB unpacked, twice with two reader threads: 2.5 GiB
/// of commit at its peak) to copy about 60 MiB of shader code out of 37 GiB.
/// False when the file cannot be read (as LoadGameFile); `found` says which shaders are there.
bool ExtractShaders(const std::filesystem::path& file, const std::filesystem::path& patch,
                    std::span<WantedShader> wanted, ExtractStats* stats = nullptr);

} // namespace Vulkan::Warmup
