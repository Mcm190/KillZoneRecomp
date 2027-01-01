// SPDX-FileCopyrightText: Copyright 2025 shadPS4 Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <filesystem>
#include <optional>
#include <span>

#include "shader_recompiler/frontend/fetch_shader.h"
#include "video_core/renderer_vulkan/vk_pipeline_cache.h"
#include "video_core/renderer_vulkan/vk_shader_util.h"

namespace Vulkan {

namespace PipelineBinaryCache {
using Key = std::vector<u8>;
struct Binary {
    Key key;
    std::vector<u8> data;
    /// gow3: a binary that is kept once for all the pipelines that hold it (SharedFile): in a
    /// pipeline's file it is a reference, `data` is empty and these say what the shared file holds.
    u64 shared_size = 0;
    u64 shared_hash = 0;
    bool Shared() const {
        return shared_size != 0;
    }
};
constexpr size_t MaxFileSize = 64 * 1024 * 1024;
constexpr u32 MaxBinaries = 32;
/// gow3: a binary of this size or more that a second pipeline holds too is kept once: one handle
/// in memory for all the pipelines restored from it, one file on disk. NVIDIA's pipelines each
/// carry the same 2 MiB dictionary (the binaries of the shaders are packed with it); a seeded cache
/// held it 11,069 times, 22 GiB of 22.3, and a pipeline restored from its own copy kept it alive.
constexpr size_t SharedBinaryBytes = 256 * 1024;

/// A pipeline's file. Version 1 has every binary's bytes; version 2, written only when a binary is
/// a reference, has a kind per binary (bytes, or the size and XXH3 of the shared file's bytes).
std::vector<u8> Encode(const Key& global, const Key& pipeline, u64 graphics_hash,
                       const std::vector<Binary>& binaries);
std::optional<std::vector<Binary>> Decode(std::span<const u8> bytes, const Key& global,
                                          const Key& pipeline, u64 graphics_hash);
/// The file of a shared binary ("<key>.shared" next to the pipelines' files) and its contents.
std::filesystem::path SharedFile(const std::filesystem::path& directory, const Key& key);
std::vector<u8> EncodeShared(const Key& global, const Key& key, std::span<const u8> data);
std::optional<std::vector<u8>> DecodeShared(std::span<const u8> bytes, const Key& global,
                                            const Key& key);
std::optional<std::vector<u8>> LoadShared(const std::filesystem::path& file, const Key& global,
                                          const Key& key);
/// Forgets the shared binaries of this process and what it learned about the driver's own cache
/// (tests: another device or folder).
void ForgetShared();
/// gow3 (RAM5): what the pipeline this thread is making is for. On NVIDIA a pipeline restored from
/// its binaries holds about 2 MiB more while it is alive than one made from its shaders (its
/// binaries are packed with a 2 MiB dictionary; owl-tools/research/RAM5-14.md). The preload makes
/// the pipelines it keeps alive (Keep) from their shaders when they have a binary file already:
/// nothing is captured or written, and the driver's own cache does the work. When that cache does
/// not have them (FromShadersIsSlow) the rest is restored from the binaries as before. A pipeline
/// the game needs now (Game) is restored, the sure way to have it fast, until the preload has
/// shown that the driver's cache has this PC's pipelines (a full batch that was not slow): from
/// then on the game's are made from their shaders too (0.14 ms each against 1.7 ms restored on
/// the test PC, and 2 MiB less held for as long as the pipeline lives). When they turn out slow
/// (GameFromShadersNote) that ends for the session.
/// A pipeline the preload makes only to have its binaries on disk and does not keep (Fill: the
/// small warm-up, or no memory left to keep it) is not made at all when its file is there:
/// restoring and destroying it filled nothing and left 0.4-0.5 GiB of freed driver memory behind
/// in a start of 8,000 of them. CreateCachedGraphicsPipeline then returns success with no
/// pipeline; only the preload asks for this, and it drops what it does not keep.
/// GOW3_BINARY_RESTORE=1: always restore (as before); 0: never when a file is there (measurement).
enum class Purpose : u8 { Game, Keep, Fill };
/// Pipelines of this process that were not made because their binaries are on disk (Fill).
u64 NotMadeOnDisk();
/// Whether the pipeline this thread made since its ScopedPurpose began has its binaries on disk
/// now: its file was there (not made, made from its shaders, or restored from it) or was written.
/// The preload lists such records (Warmup::ParseFilled) so a small warm-up does not read them again.
bool OnDisk();
/// The small warm-up runs (free commit is short): the game's pipelines that have a binary file are
/// made from their shaders without the preload's proof that the driver's own cache has them, where
/// this driver's binaries carry a big shared one (2 MiB a restored pipeline on NVIDIA). Slow ones
/// (GameFromShadersNote) end it for the session, as with the proof.
void SetTightCommit(bool tight);
class ScopedPurpose {
public:
    explicit ScopedPurpose(Purpose purpose);
    ~ScopedPurpose();
    ScopedPurpose(const ScopedPurpose&) = delete;
    ScopedPurpose& operator=(const ScopedPurpose&) = delete;

private:
    Purpose before;
};
/// Pipelines made from their shaders are judged FromShadersSamples at a time: slow when one took
/// more than FromShadersSlowNs on average (a hit in the driver's cache took 3-6 ms on the test PC;
/// a compile that the cache does not have takes tens to hundreds).
constexpr u64 FromShadersSamples = 64;
constexpr u64 FromShadersSlowNs = 15'000'000;
constexpr bool FromShadersIsSlow(u64 count, u64 total_ns) {
    return count >= FromShadersSamples && total_ns / count > FromShadersSlowNs;
}
/// gow3: the preload switches to restoring only after FromShadersSlowWindows slow windows in a row.
/// In the switches seen on the test PC (RTX 4090, 12-29: al5, bz5, bz6) the driver's own cache had
/// lost part of the pipelines: they took about 2 ms each from their shaders (0.02-0.3 ms in almost
/// every start that did not switch). al5 and bz6 made 9,630 and 11,031 that way, every window under
/// FromShadersSlowNs, before one window went over (16.0 and 22.5 ms); in bz5 the first window did
/// (19.2 ms). Restoring was no faster (2.1-3.2 ms each in bz6) and held about 2 MiB more per
/// pipeline: preload peaks of 10.4-11.7 GB. A driver cache that lacks most of them keeps the windows
/// slow, and the switch comes one window later.
constexpr u32 FromShadersSlowWindows = 2;
/// Counts the slow windows in a row; true when the preload has to switch.
constexpr bool FromShadersSwitches(u32& slow_in_a_row, bool slow) {
    slow_in_a_row = slow ? slow_in_a_row + 1 : 0;
    return slow_in_a_row >= FromShadersSlowWindows;
}
/// The game's own pipelines made from their shaders are judged GameFromShadersSamples at a time:
/// slow as soon as the ones of the window have taken more than GameFromShadersBudgetNs together.
/// A pipeline the driver's cache does not have takes that long alone on most PCs (427 ms on
/// average in a player's log) and ends it at once, as the single limit of 25 ms did before; a
/// hiccup of tens of ms among hits of 0.2-0.4 ms no longer does. Measured at a tight commit limit
/// (block fin7, run S2): one pipeline of 29.3 ms ended it, the 255 the level needed after it were
/// restored (1.1 ms and 2 MiB each instead of 0.4 ms), and the first restore was a wait of 86 ms.
constexpr u64 GameFromShadersSamples = 16;
constexpr u64 GameFromShadersBudgetNs = 120'000'000;
/// Adds a pipeline that took `ns` to the window; true when the game's pipelines are slow.
constexpr bool GameFromShadersNote(u64& window, u64& window_ns, u64 ns) {
    window_ns += ns;
    if (window_ns > GameFromShadersBudgetNs) {
        return true;
    }
    if (++window >= GameFromShadersSamples) {
        window = 0;
        window_ns = 0;
    }
    return false;
}
bool Save(const std::filesystem::path& file, std::span<const u8> bytes);
/// `or_untagged`: a file whose stored hash is 0 loads too (a file from before the driver tags,
/// PipelineFallback::DriverTag, which CreateCachedGraphicsPipeline stores in that field).
std::optional<std::vector<Binary>> Load(const std::filesystem::path& file, const Key& global,
                                        const Key& pipeline, u64 graphics_hash,
                                        bool or_untagged = false);
} // namespace PipelineBinaryCache

vk::ResultValue<vk::UniquePipeline> CreateCachedGraphicsPipeline(
    vk::Device device, vk::PipelineCache cache, const vk::GraphicsPipelineCreateInfo& info,
    const GraphicsPipelineKey& key, const vk::PipelineBinaryKeyKHR& global_key,
    const std::filesystem::path& directory);
void ReportPipelineBinaryCache();

void RegisterPipelineData(const ComputePipelineKey& key,
                          ComputePipeline::SerializationSupport& sdata);
void RegisterPipelineData(const GraphicsPipelineKey& key, u64 hash,
                          GraphicsPipeline::SerializationSupport& sdata);
void RegisterShaderMeta(const Shader::Info& info,
                        const std::optional<Shader::Gcn::FetchShaderData>& fetch_shader_data,
                        const Shader::StageSpecialization& spec, size_t perm_hash, size_t perm_idx);
void RegisterShaderBinary(std::vector<u32>&& spv, u64 pgm_hash, size_t perm_idx);
/// False for an older format, another binary version, or a motion vertex shader.
bool LoadShaderMeta(Serialization::Archive& ar, Shader::Info& info,
                    std::optional<Shader::Gcn::FetchShaderData>& fetch_shader_data,
                    Shader::StageSpecialization& spec, size_t& perm_idx);
/// gow3: the version the shader blobs of this run carry (settings that change the SPIR-V
/// included).
u32 ShaderBinaryVersionInUse();
/// The version a pipeline record written now gets: another one with the Intel switches that change it.
u32 PipelineKeyVersionInUse();
/// gow3: name of a shader binary in the cache: "<hash>_<permutation>"; the sun shadow resolve shaders
/// recompiled with "Softer shadow edges" (GOW3_SOFT_SHADOWS) end in "s", so the two variants never
/// replace each other. Their metas carry the switch in their version (vk_shader_binary_name.h) and
/// the rest of the cache does not: nothing else is recompiled when the setting changes.
std::string ShaderBinaryName(u64 pgm_hash, size_t perm_idx);
bool SoftShadowVariant(u64 pgm_hash);
/// gow3: the light classification shader recompiled with GOW3_LIGHT_TILE_FIX (on by default).
bool LightTileVariant(u64 pgm_hash);
/// gow3: reads the meta of a light classification shader variant written with either position of
/// GOW3_LIGHT_TILE_FIX. `other`: written with the other position than this session's (the shader
/// warm-up rebuilds such a variant in place before the game, so its pipelines keep their records).
/// False for any other meta, an older format or another binary version.
bool ReadLightTileMeta(Serialization::Archive& ar, Shader::Info& info,
                       Shader::StageSpecialization& spec, size_t& perm_idx, bool& other);

} // namespace Vulkan
