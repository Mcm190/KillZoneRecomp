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
/// Forgets the shared binaries of this process (tests: another device or folder).
void ForgetShared();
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
/// gow3: name of a shader binary in the cache: "<hash>_<permutation>"; the sun shadow resolve shaders
/// recompiled with "Softer shadow edges" (GOW3_SOFT_SHADOWS) end in "s", so the two variants never
/// replace each other. Their metas carry the switch in their version (vk_shader_binary_name.h) and
/// the rest of the cache does not: nothing else is recompiled when the setting changes.
std::string ShaderBinaryName(u64 pgm_hash, size_t perm_idx);
bool SoftShadowVariant(u64 pgm_hash);

} // namespace Vulkan
