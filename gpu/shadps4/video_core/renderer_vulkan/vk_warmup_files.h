// SPDX-FileCopyrightText: Copyright 2026 OWL fork
// SPDX-License-Identifier: GPL-2.0-or-later
// gow3: files of the first-run shader warm-up. The warm-up itself, and the idea of rebuilding
// the shaders from the player's own game files, are Mevlock's work
// (https://github.com/Mevlock/uncharted_pc-dev, GPL-2.0-or-later).
//
// Nothing here needs the GPU or the game: the list that ships with the port, the index of where
// its shaders are in the game files, and reading them from there (tests/test_warmup_index.cpp).

#pragma once

#include <filesystem>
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
inline constexpr u64 LowCommitMiB = 12000;  ///< less free commit than this: no warm-up at all
inline constexpr u64 KeepCommitMiB = 14000; ///< preloaded pipelines stay alive while more is free
inline constexpr u64 KeepRamMiB = 2500;     ///< ... and more free RAM than this (below it Windows would page)
bool IsLowCommit(u64 free_commit_mib);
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
bool KeepPipeline(u64 free_commit_mib, u64 free_ram_mib, u64 ram_reserve_mib = KeepRamMiB);
/// After a preload that stopped keeping: whether Windows' commit limit (RAM + page file), not the free
/// RAM, stopped it (free commit near KeepCommitMiB while the RAM is well above its reserve), so the
/// player's note names the page file instead of telling them RAM is tight with 16 GB free.
bool CommitStoppedKeep(u64 free_commit_mib, u64 free_ram_mib, u64 ram_reserve_mib);
/// Warm-up threads for the free RAM: each building pipeline holds driver memory.
u32 ThreadsForRam(u64 free_ram_mib, u32 wanted);
/// Whether the texture pack may read and upload more images with this much free RAM (MiB): each load
/// holds the file and a staging copy in system memory. Stops under PackStopRamMiB and starts again
/// above PackResumeRamMiB (`loading` is the current state), so it does not flip every second.
inline constexpr u64 PackStopRamMiB = 2560, PackResumeRamMiB = 3584;
bool PackMayLoad(u64 free_ram_mib, bool loading);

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

} // namespace Vulkan::Warmup
