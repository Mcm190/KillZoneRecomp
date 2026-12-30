// SPDX-FileCopyrightText: Copyright 2025-2026 shadPS4 Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdlib>
#include <deque>
#include <mutex>
#include <shared_mutex>
#include <thread>
#include <unordered_map>
#include <unordered_set>
#include <fstream>
#include <map>
#ifdef _WIN32
#include <windows.h>
#include <psapi.h>
#endif
#include "shader_recompiler/recompiler_toggles.h"
#include "shader_recompiler/ir/passes/light_tile_bounds.h"
#include "shader_recompiler/ir/passes/shadow_filter_taps.h"
#include "shader_recompiler/device_fallbacks.h"
#include "common/hash.h"
#include "common/serdes.h"
#include "common/scope_exit.h"
#include "video_core/renderer_vulkan/vk_pipeline_serialization.h"
#include "video_core/renderer_vulkan/vk_shader_binary_name.h"
#include "common/thread.h"
#include "gow3_overlay.h"
#include "core/emulator_settings.h"
#include "shader_recompiler/frontend/fetch_shader.h"
#include "shader_recompiler/info.h"
#include "video_core/cache_storage.h"
#include "video_core/renderer_vulkan/gow3_motion_preload.h"
#include "video_core/renderer_vulkan/vk_amd_paths.h"
#include "video_core/renderer_vulkan/vk_instance.h"
#include "video_core/renderer_vulkan/vk_intel_compat.h"
#include "video_core/renderer_vulkan/vk_key_layout.h"
#include "video_core/renderer_vulkan/vk_lighting_test.h"
#include "video_core/renderer_vulkan/vk_pipeline_cache.h"
#include "video_core/renderer_vulkan/vk_pipeline_fallback.h"
#include "video_core/renderer_vulkan/vk_shader_util.h"
#include "video_core/renderer_vulkan/vk_texture_pack.h"
#include "video_core/renderer_vulkan/vk_warmup_inbox.h"
#include "video_core/renderer_vulkan/vk_warmup_memory.h"

namespace Serialization {
/* You should increment versions below once corresponding serialization scheme is changed. */
static constexpr u32 ShaderBinaryVersion = 8u; // gow3: ps4_core backports BP03/04/05/06 (2026-10-25)
static constexpr u32 ShaderMetaVersion = 7u; // gow3: ImageResource::needs_native
static constexpr u32 PipelineKeyVersion = 5u; // gow3: Info layout (ImageResource::needs_native)

// gow3: the shader meta stores Shader::InfoPersistent and the shipped shader list stores
// sizeof(RuntimeInfo) and StageSpecialization bytes raw. An upstream pick that changes one of
// these layouts must bump the matching version above (and the list must be checked with
// warmup-build-test); these checks stop such a change from slipping in unnoticed
// (gpu/CATCHUP.md).
static_assert(sizeof(Shader::InfoPersistent) == 6368 && ShaderMetaVersion == 7u,
              "Shader::InfoPersistent changed: bump ShaderMetaVersion, then update this check");
static_assert(sizeof(Shader::RuntimeInfo) == 280,
              "Shader::RuntimeInfo changed: the shipped shader list (warmup/) no longer loads");
} // namespace Serialization

namespace Vulkan {

namespace {
// gow3: the test knobs that change recompiled SPIR-V (GOW3_LIGHTING_TEST=dref,
// GOW3_AMD_PATHS_OFF=shaderext) get their own shader binary cache version.
// The recompiler switches of recompiler_toggles.h (GOW3_LDS_SMALL/MULTI/READLANE, GOW3_WQM,
// GOW3_LANE_DIVERGENCE, GOW3_RFL_ALL; ps4_core) and the Intel device fallbacks also change the
// SPIR-V: each gets its own bit field above the base and the lighting salt, which stay below 64
// (Shader::ComposeShaderBinaryVersion, shader_recompiler/device_fallbacks.h). GOW3_SOFT_SHADOWS
// changes two shaders only: its bit is in their metas alone (ShaderBinaryNames::MetaBinaryVersion).
static_assert(Serialization::ShaderBinaryVersion + 16u * 3u < Shader::ToggleSaltUnit,
              "the base version and the lighting salt reach the recompiler switches' bits");
u32 CurrentShaderBinaryVersion() {
    return Shader::ComposeShaderBinaryVersion(
        LightingTest::ShaderBinaryVersion(
            Serialization::ShaderBinaryVersion,
            LightingTest::ShaderBinarySalt(LightingTest::Current().dref,
                                           AmdPathsOff::Current().shaderext)),
        Shader::Toggles::ShaderBinarySalt(),
        Shader::ShaderBinarySalt(Shader::ActiveDeviceFallbacks()));
}

// gow3 (issue #14): the Intel switches that change what a pipeline record holds (its vertex
// layout, its rectangle helper shaders) get their own record version: records made without them
// are not replayed with them (and the other way round). Zero on other GPUs: the version stays.
u32 CurrentPipelineKeyVersion() {
    return Serialization::PipelineKeyVersion +
           1000u * IntelCompat::PipelineKeySalt(IntelCompat::Active());
}
} // namespace

namespace PipelineBinaryCache {
bool ValidKey(const Key& key) {
    return !key.empty() && key.size() <= VK_MAX_PIPELINE_BINARY_KEY_SIZE_KHR;
}
std::vector<u8> Encode(const Key& global, const Key& pipeline, u64 graphics_hash,
                       const std::vector<Binary>& binaries) {
    if (!ValidKey(global) || !ValidKey(pipeline) || binaries.empty() ||
        binaries.size() > MaxBinaries) {
        return {};
    }
    std::vector<u8> bytes;
    const auto append = [&](const auto& value) {
        const auto* p = reinterpret_cast<const u8*>(&value);
        bytes.insert(bytes.end(), p, p + sizeof(value));
    };
    const auto blob = [&](const auto& data) {
        append(u32(data.size()));
        bytes.insert(bytes.end(), data.begin(), data.end());
    };
    // gow3: version 2 only where a binary is a reference to its shared file: a cache without one
    // stays readable by older builds.
    const bool references = std::ranges::any_of(binaries, &Binary::Shared);
    append(u32{0x31425047}); // GPB1, little-endian Windows/Linux cache format.
    append(u32{references ? 2u : 1u});
    append(graphics_hash);
    blob(global);
    blob(pipeline);
    append(u32(binaries.size()));
    for (const auto& binary : binaries) {
        if (!ValidKey(binary.key) || binary.Shared() != binary.data.empty() ||
            binary.data.size() > MaxFileSize || binary.shared_size > MaxFileSize ||
            bytes.size() + binary.key.size() + binary.data.size() + 32 > MaxFileSize) {
            return {};
        }
        blob(binary.key);
        if (references) {
            append(u32{binary.Shared() ? 1u : 0u});
        }
        if (binary.Shared()) {
            append(binary.shared_size);
            append(binary.shared_hash);
        } else {
            blob(binary.data);
        }
    }
    append(u64{XXH3_64bits(bytes.data(), bytes.size())});
    return bytes;
}
std::optional<std::vector<Binary>> Decode(std::span<const u8> bytes, const Key& global,
                                          const Key& pipeline, u64 graphics_hash) {
    if (bytes.size() < 8 || bytes.size() > MaxFileSize || !ValidKey(global) ||
        !ValidKey(pipeline)) {
        return std::nullopt;
    }
    u64 checksum;
    std::memcpy(&checksum, bytes.data() + bytes.size() - 8, 8);
    bytes = bytes.first(bytes.size() - 8);
    if (checksum != XXH3_64bits(bytes.data(), bytes.size())) {
        return std::nullopt;
    }
    size_t offset = 0;
    const auto read = [&](auto& value) {
        if (sizeof(value) > bytes.size() - offset) {
            return false;
        }
        std::memcpy(&value, bytes.data() + offset, sizeof(value));
        offset += sizeof(value);
        return true;
    };
    const auto blob = [&](auto& data, size_t limit) {
        u32 size;
        if (!read(size) || !size || size > limit || size > bytes.size() - offset) {
            return false;
        }
        data.assign(bytes.begin() + offset, bytes.begin() + offset + size);
        offset += size;
        return true;
    };
    u32 magic, version, count;
    u64 stored_hash;
    Key stored_global, stored_pipeline;
    if (!read(magic) || magic != 0x31425047 || !read(version) || (version != 1 && version != 2) ||
        !read(stored_hash) || stored_hash != graphics_hash || !blob(stored_global, 32) ||
        stored_global != global || !blob(stored_pipeline, 32) || stored_pipeline != pipeline ||
        !read(count) || !count || count > MaxBinaries) {
        return std::nullopt;
    }
    std::vector<Binary> binaries(count);
    for (auto& binary : binaries) {
        u32 kind = 0;
        if (!blob(binary.key, 32) || (version == 2 && (!read(kind) || kind > 1))) {
            return std::nullopt;
        }
        if (kind == 1) {
            if (!read(binary.shared_size) || !read(binary.shared_hash) || !binary.shared_size ||
                binary.shared_size > MaxFileSize) {
                return std::nullopt;
            }
        } else if (!blob(binary.data, MaxFileSize)) {
            return std::nullopt;
        }
    }
    return offset == bytes.size() ? std::optional{std::move(binaries)} : std::nullopt;
}
std::filesystem::path SharedFile(const std::filesystem::path& directory, const Key& key) {
    std::string name;
    for (const auto byte : key) {
        name += fmt::format("{:02x}", byte);
    }
    return directory / (name + ".shared");
}
std::vector<u8> EncodeShared(const Key& global, const Key& key, std::span<const u8> data) {
    if (!ValidKey(global) || !ValidKey(key) || data.empty() || data.size() + 128 > MaxFileSize) {
        return {};
    }
    std::vector<u8> bytes;
    const auto append = [&](const auto& value) {
        const auto* p = reinterpret_cast<const u8*>(&value);
        bytes.insert(bytes.end(), p, p + sizeof(value));
    };
    const auto blob = [&](const auto& part) {
        append(u32(part.size()));
        bytes.insert(bytes.end(), part.begin(), part.end());
    };
    append(u32{0x53425047}); // GPBS
    append(u32{1});
    blob(global);
    blob(key);
    blob(data);
    append(u64{XXH3_64bits(bytes.data(), bytes.size())});
    return bytes;
}
std::optional<std::vector<u8>> DecodeShared(std::span<const u8> bytes, const Key& global,
                                            const Key& key) {
    if (bytes.size() < 8 || bytes.size() > MaxFileSize || !ValidKey(global) || !ValidKey(key)) {
        return std::nullopt;
    }
    u64 checksum;
    std::memcpy(&checksum, bytes.data() + bytes.size() - 8, 8);
    bytes = bytes.first(bytes.size() - 8);
    if (checksum != XXH3_64bits(bytes.data(), bytes.size())) {
        return std::nullopt;
    }
    size_t offset = 0;
    const auto read = [&](u32& value) {
        if (sizeof(value) > bytes.size() - offset) {
            return false;
        }
        std::memcpy(&value, bytes.data() + offset, sizeof(value));
        offset += sizeof(value);
        return true;
    };
    const auto blob = [&](std::vector<u8>& part, size_t limit) {
        u32 size;
        if (!read(size) || !size || size > limit || size > bytes.size() - offset) {
            return false;
        }
        part.assign(bytes.begin() + offset, bytes.begin() + offset + size);
        offset += size;
        return true;
    };
    u32 magic, version;
    Key stored_global, stored_key;
    std::vector<u8> data;
    if (!read(magic) || magic != 0x53425047 || !read(version) || version != 1 ||
        !blob(stored_global, 32) || stored_global != global || !blob(stored_key, 32) ||
        stored_key != key || !blob(data, MaxFileSize) || offset != bytes.size()) {
        return std::nullopt;
    }
    return data;
}
bool Save(const std::filesystem::path& file, std::span<const u8> bytes) {
    if (bytes.empty() || bytes.size() > MaxFileSize) {
        return false;
    }
    std::error_code error;
    std::filesystem::create_directories(file.parent_path(), error);
    if (error) {
        return false;
    }
    // Unique siblings avoid concurrent writers truncating one another's temporary data.
    static std::atomic<u64> sequence{0};
    auto temp = file;
    temp += "." + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()) +
            "." + std::to_string(sequence++) + ".tmp";
    bool written = false;
    {
        std::ofstream stream(temp, std::ios::binary | std::ios::trunc);
        if (stream) {
            stream.write(reinterpret_cast<const char*>(bytes.data()), bytes.size());
            stream.flush();
            written = bool(stream);
            stream.close();
            written = written && !stream.fail();
        }
    }
    bool renamed = false;
    if (written) {
#ifdef _WIN32
        renamed = MoveFileExW(temp.c_str(), file.c_str(), MOVEFILE_REPLACE_EXISTING) != 0;
#else
        std::filesystem::rename(temp, file, error);
        renamed = !error;
#endif
    }
    if (!renamed) {
        std::filesystem::remove(temp, error);
    }
    return renamed;
}
std::optional<std::vector<Binary>> Load(const std::filesystem::path& file, const Key& global,
                                        const Key& pipeline, u64 graphics_hash,
                                        bool or_untagged) {
    std::ifstream stream(file, std::ios::binary | std::ios::ate);
    if (!stream) {
        return std::nullopt;
    }
    const auto size = stream.tellg();
    if (size <= 0 || size > std::streamoff(MaxFileSize)) {
        return std::nullopt;
    }
    std::vector<u8> bytes(static_cast<size_t>(size));
    stream.seekg(0);
    if (!stream.read(reinterpret_cast<char*>(bytes.data()), bytes.size())) {
        return std::nullopt;
    }
    if (or_untagged && bytes.size() >= 16) {
        // The stored hash follows the magic and the version (Encode).
        u64 stored;
        std::memcpy(&stored, bytes.data() + 8, sizeof(stored));
        if (stored == 0) {
            graphics_hash = 0;
        }
    }
    return Decode(bytes, global, pipeline, graphics_hash);
}
std::optional<std::vector<u8>> LoadShared(const std::filesystem::path& file, const Key& global,
                                          const Key& key) {
    std::ifstream stream(file, std::ios::binary | std::ios::ate);
    if (!stream) {
        return std::nullopt;
    }
    const auto size = stream.tellg();
    if (size <= 0 || size > std::streamoff(MaxFileSize)) {
        return std::nullopt;
    }
    std::vector<u8> bytes(static_cast<size_t>(size));
    stream.seekg(0);
    if (!stream.read(reinterpret_cast<char*>(bytes.data()), bytes.size())) {
        return std::nullopt;
    }
    return DecodeShared(bytes, global, key);
}
} // namespace PipelineBinaryCache

namespace {
std::atomic<u64> binary_hits{}, binary_misses{}, binary_rejected{}, binary_saved{}, binary_errors{};
std::atomic<u64> binary_restore_ns{}, binary_compile_ns{};
std::atomic<u64> binary_restore_calls{}, binary_compile_calls{};
std::atomic<u64> binary_key_ns{}, binary_load_ns{}, binary_handles_ns{};
u64 ElapsedNs(std::chrono::steady_clock::time_point started) {
    return u64(std::chrono::duration_cast<std::chrono::nanoseconds>(
                   std::chrono::steady_clock::now() - started).count());
}
PipelineBinaryCache::Key BinaryKey(const vk::PipelineBinaryKeyKHR& key) {
    if (!key.keySize || key.keySize > VK_MAX_PIPELINE_BINARY_KEY_SIZE_KHR) {
        return {};
    }
    return {key.key.begin(), key.key.begin() + key.keySize};
}

// gow3: shared binaries (PipelineBinaryCache::SharedBinaryBytes). One table for the process: the
// handle every pipeline is restored from, and whether the binary's shared file is known good.
// The table is small on purpose: a driver whose large binaries all differ fills it and then
// works as before (a handle per pipeline, the bytes in each pipeline's file).
// GOW3_SHARED_BINARIES=0: nothing is shared and no reference is written; references that are in
// the files are still read.
constexpr size_t MaxSharedBinaries = 16;
struct SharedBinary {
    PipelineBinaryCache::Key key;
    u64 hash = 0;
    u64 size = 0;
    VkPipelineBinaryKHR handle = VK_NULL_HANDLE; ///< made by the first restore that needs it
    u32 holders = 0;                             ///< pipelines of this run that hold it
    std::filesystem::path good_file;             ///< its shared file, once known to be good
};
std::mutex shared_mutex;
std::vector<SharedBinary> shared_binaries;
std::atomic<u64> shared_uses{}, shared_rewritten{};
// gow3 (RAM5): pipelines made from their shaders although they have a binary file (see Purpose).
std::atomic<u64> from_shaders{}, from_shaders_ns{}, not_made_on_disk{}, game_from_shaders{};
std::atomic<bool> shaders_slow{false};
/// A full batch of the preload was made from shaders and was not slow; one of the game's was.
std::atomic<bool> shaders_proven{false}, game_shaders_slow{false};
std::mutex from_shaders_mutex;
u64 from_shaders_window = 0, from_shaders_window_ns = 0;
u32 from_shaders_slow_windows = 0; ///< FromShadersSwitches, under from_shaders_mutex
u64 game_window = 0, game_window_ns = 0; ///< GameFromShadersNote, under from_shaders_mutex
thread_local PipelineBinaryCache::Purpose thread_purpose = PipelineBinaryCache::Purpose::Game;
/// The pipeline this thread made last has its binaries on disk (PipelineBinaryCache::OnDisk).
thread_local bool thread_on_disk = false;
/// gow3 (RAM5): the small warm-up builds most pipelines for the disk only, so it has no batch of
/// kept ones to judge the driver's own cache by (shaders_proven). With commit that short the 2 MiB
/// a restored pipeline holds is what the game cannot spare (650 pipelines of a chapter: 1.3 GiB):
/// where this driver's binaries carry the big shared one (a ".shared" file is in the folder, or
/// one was met in this process) the game's pipelines are made from their shaders without that
/// proof. Slow ones still end it (GameFromShadersNote).
std::atomic<bool> commit_tight{false};
std::atomic<int> shared_on_disk{-1}; ///< -1: the folder was not looked at yet
/// 0: the rule; 1: always restore; 2: never restore when a file is there.
int RestoreRule() {
    static const int rule = [] {
        const char* v = std::getenv("GOW3_BINARY_RESTORE");
        return !v || !*v ? 0 : v[0] == '0' ? 2 : 1;
    }();
    return rule;
}
bool SharedKnown(const std::filesystem::path& directory);
bool FromShaders(const std::filesystem::path& directory) {
    if (const int rule = RestoreRule()) {
        return rule == 2;
    }
    if (shaders_slow.load(std::memory_order_relaxed)) {
        return false;
    }
    if (thread_purpose == PipelineBinaryCache::Purpose::Keep) {
        return true;
    }
    if (thread_purpose != PipelineBinaryCache::Purpose::Game ||
        game_shaders_slow.load(std::memory_order_relaxed)) {
        return false;
    }
    return shaders_proven.load(std::memory_order_relaxed) ||
           (commit_tight.load(std::memory_order_relaxed) && SharedKnown(directory));
}
void NoteFromShaders(u64 ns) {
    from_shaders_ns += ns;
    ++from_shaders;
    if (thread_purpose == PipelineBinaryCache::Purpose::Game) {
        ++game_from_shaders;
        if (RestoreRule() != 0 || game_shaders_slow.load(std::memory_order_relaxed)) {
            return;
        }
        std::scoped_lock lock{from_shaders_mutex};
        if (PipelineBinaryCache::GameFromShadersNote(game_window, game_window_ns, ns) &&
            !game_shaders_slow.exchange(true)) {
            std::printf("Pipeline binary cache: the last %llu pipelines the game needed took "
                        "%.1f ms from their shaders, this one %.1f ms (the driver's own cache "
                        "does not have them): from here on the game's pipelines are restored "
                        "from their binaries\n",
                        static_cast<unsigned long long>(game_window + 1), game_window_ns / 1e6,
                        ns / 1e6);
        }
        return;
    }
    std::scoped_lock lock{from_shaders_mutex};
    from_shaders_window_ns += ns;
    if (++from_shaders_window < PipelineBinaryCache::FromShadersSamples) {
        return;
    }
    const bool slow =
        PipelineBinaryCache::FromShadersIsSlow(from_shaders_window, from_shaders_window_ns);
    const double each = from_shaders_window_ns / 1e6 / from_shaders_window;
    const u64 window = from_shaders_window;
    from_shaders_window = 0;
    from_shaders_window_ns = 0;
    if (!slow) {
        shaders_proven.store(true, std::memory_order_relaxed);
    }
    const bool switches =
        PipelineBinaryCache::FromShadersSwitches(from_shaders_slow_windows, slow);
    if (slow && !switches && RestoreRule() == 0 && !shaders_slow.load(std::memory_order_relaxed)) {
        std::printf("Pipeline binary cache: %llu pipelines took %.1f ms each from their shaders "
                    "(slow): the rest is restored from the binaries only if the next %llu are "
                    "slow too\n",
                    static_cast<unsigned long long>(window), each,
                    static_cast<unsigned long long>(PipelineBinaryCache::FromShadersSamples));
    }
    if (switches && RestoreRule() == 0 && !shaders_slow.exchange(true)) {
        std::printf("Pipeline binary cache: making pipelines from their shaders takes %.1f ms "
                    "each here (the driver's own cache does not have them): the rest is restored "
                    "from the binaries\n",
                    each);
    }
}
bool SharedBinariesOn() {
    static const bool on = [] {
        const char* env = std::getenv("GOW3_SHARED_BINARIES");
        return !env || std::strcmp(env, "0") != 0;
    }();
    return on;
}
/// Whether this driver's pipeline binaries carry a big shared one: one was met in this process, or
/// a ".shared" file is in the folder (looked for once).
bool SharedKnown(const std::filesystem::path& directory) {
    {
        std::scoped_lock lock{shared_mutex};
        if (!shared_binaries.empty()) {
            return true;
        }
    }
    int known = shared_on_disk.load(std::memory_order_relaxed);
    if (known < 0) {
        known = 0;
        std::error_code ec;
        for (std::filesystem::directory_iterator it{directory, ec}, end; !ec && it != end;
             it.increment(ec)) {
            if (it->path().extension() == ".shared") {
                known = 1;
                break;
            }
        }
        shared_on_disk.store(known, std::memory_order_relaxed);
    }
    return known == 1;
}
/// The table's entry of a binary, added while there is room. Null: no room, or the key is there
/// with other bytes (then it is not one binary). The caller holds shared_mutex.
SharedBinary* SharedEntry(const PipelineBinaryCache::Key& key, u64 hash, u64 size) {
    for (auto& shared : shared_binaries) {
        if (shared.key == key) {
            return shared.hash == hash && shared.size == size ? &shared : nullptr;
        }
    }
    if (shared_binaries.size() >= MaxSharedBinaries) {
        return nullptr;
    }
    SharedBinary added;
    added.key = key;
    added.hash = hash;
    added.size = size;
    shared_binaries.push_back(std::move(added));
    return &shared_binaries.back();
}
VkPipelineBinaryKHR MakeBinaryHandle(vk::Device device, const PipelineBinaryCache::Key& binary_key,
                                     std::span<const u8> bytes) {
    VkPipelineBinaryKeyKHR key{VK_STRUCTURE_TYPE_PIPELINE_BINARY_KEY_KHR};
    key.keySize = u32(binary_key.size());
    std::ranges::copy(binary_key, key.key);
    VkPipelineBinaryDataKHR data{bytes.size(), const_cast<u8*>(bytes.data())};
    VkPipelineBinaryKeysAndDataKHR stored{1, &key, &data};
    VkPipelineBinaryCreateInfoKHR info{VK_STRUCTURE_TYPE_PIPELINE_BINARY_CREATE_INFO_KHR};
    info.pKeysAndDataInfo = &stored;
    VkPipelineBinaryKHR handle = VK_NULL_HANDLE;
    VkPipelineBinaryHandlesInfoKHR output{VK_STRUCTURE_TYPE_PIPELINE_BINARY_HANDLES_INFO_KHR};
    output.pipelineBinaryCount = 1;
    output.pPipelineBinaries = &handle;
    if (VULKAN_HPP_DEFAULT_DISPATCHER.vkCreatePipelineBinariesKHR(device, &info, nullptr,
                                                                  &output) != VK_SUCCESS) {
        return VK_NULL_HANDLE;
    }
    return handle;
}
/// The handle to restore a pipeline from a large binary or from a reference to a shared file.
/// `hash`: XXH3 of the bytes. `owned`: the handle is the caller's to destroy (nothing is shared:
/// the switch is off or the table is full); else it is the table's and lives with the device.
/// Null: the bytes cannot be had or the driver refuses them, the pipeline is compiled again.
VkPipelineBinaryKHR LargeHandle(vk::Device device, const std::filesystem::path& directory,
                                const PipelineBinaryCache::Key& global,
                                const PipelineBinaryCache::Binary& binary, u64 hash, bool& owned) {
    using namespace PipelineBinaryCache;
    owned = false;
    const u64 size = binary.Shared() ? binary.shared_size : binary.data.size();
    std::scoped_lock lock{shared_mutex};
    SharedBinary* entry = SharedBinariesOn() ? SharedEntry(binary.key, hash, size) : nullptr;
    if (entry && entry->handle) {
        ++shared_uses;
        return entry->handle;
    }
    std::vector<u8> loaded;
    std::span<const u8> bytes = binary.data;
    if (binary.Shared()) {
        const auto file = SharedFile(directory, binary.key);
        auto there = LoadShared(file, global, binary.key);
        if (!there || there->size() != size || XXH3_64bits(there->data(), there->size()) != hash) {
            return VK_NULL_HANDLE;
        }
        loaded = std::move(*there);
        bytes = loaded;
        if (entry) {
            entry->good_file = file;
        }
    }
    const auto handle = MakeBinaryHandle(device, binary.key, bytes);
    if (!handle) {
        return VK_NULL_HANDLE;
    }
    if (!entry) {
        owned = true;
        return handle;
    }
    entry->handle = handle;
    ++shared_uses;
    std::printf("Pipeline binary cache: a binary of %llu KiB is kept once for every pipeline that "
                "holds it\n",
                static_cast<unsigned long long>(size / 1024));
    std::fflush(stdout);
    return handle;
}
/// Whether a large binary (with its bytes, `hash` their XXH3) goes into a pipeline's file as a
/// reference: its shared file is good, or a second pipeline of this run holds it and the shared
/// file could be written now. The first pipeline keeps the bytes (a lone large binary of another
/// driver is not worth a file of its own).
bool StoreShared(const std::filesystem::path& directory, const PipelineBinaryCache::Key& global,
                 const PipelineBinaryCache::Binary& binary, u64 hash) {
    using namespace PipelineBinaryCache;
    if (!SharedBinariesOn() || binary.data.size() < SharedBinaryBytes) {
        return false;
    }
    std::scoped_lock lock{shared_mutex};
    SharedBinary* entry = SharedEntry(binary.key, hash, binary.data.size());
    if (!entry) {
        return false;
    }
    ++entry->holders;
    const auto file = SharedFile(directory, binary.key);
    if (entry->good_file == file) {
        return true;
    }
    if (const auto there = LoadShared(file, global, binary.key);
        there && there->size() == binary.data.size() &&
        XXH3_64bits(there->data(), there->size()) == hash) {
        entry->good_file = file;
        return true;
    }
    if (entry->holders < 2 || !Save(file, EncodeShared(global, binary.key, binary.data))) {
        return false;
    }
    entry->good_file = file;
    return true;
}
/// A pipeline's binaries as they go into its file: the large ones that are shared as references.
/// `changed`: at least one became a reference.
std::vector<PipelineBinaryCache::Binary> ForFile(
    const std::filesystem::path& directory, const PipelineBinaryCache::Key& global,
    const std::vector<PipelineBinaryCache::Binary>& binaries, bool& changed) {
    using namespace PipelineBinaryCache;
    changed = false;
    std::vector<Binary> out;
    out.reserve(binaries.size());
    for (const auto& binary : binaries) {
        if (binary.Shared() || binary.data.size() < SharedBinaryBytes) {
            out.push_back(binary);
            continue;
        }
        const u64 hash = XXH3_64bits(binary.data.data(), binary.data.size());
        if (StoreShared(directory, global, binary, hash)) {
            Binary reference;
            reference.key = binary.key;
            reference.shared_size = binary.data.size();
            reference.shared_hash = hash;
            out.push_back(std::move(reference));
            changed = true;
        } else {
            out.push_back(binary);
        }
    }
    return out;
}

std::optional<std::vector<PipelineBinaryCache::Binary>> LoadLegacyBinary(
    const std::filesystem::path& directory, const std::string& name,
    const PipelineBinaryCache::Key& global, const PipelineBinaryCache::Key& pipeline) {
    using Index = std::unordered_multimap<std::string, std::pair<std::filesystem::path, u64>>;
    static std::mutex mutex;
    static std::map<std::filesystem::path, Index> indexes;
    std::vector<std::pair<std::filesystem::path, u64>> candidates;
    {
        std::scoped_lock lock{mutex};
        auto [it, inserted] = indexes.try_emplace(directory);
        if (inserted) {
            std::error_code error;
            for (std::filesystem::directory_iterator files(directory, error), end;
                 !error && files != end; files.increment(error)) {
                const auto stem = files->path().stem().string();
                if (files->path().extension() != ".bin" || stem.size() < 18 || stem[16] != '_') {
                    continue;
                }
                try {
                    size_t used = 0;
                    const auto hash = std::stoull(stem.substr(0, 16), &used, 16);
                    if (used == 16) {
                        it->second.emplace(stem.substr(17), std::pair{files->path(), hash});
                    }
                } catch (const std::exception&) {
                }
            }
        }
        const auto [first, last] = it->second.equal_range(name);
        for (auto entry = first; entry != last; ++entry) {
            candidates.push_back(entry->second);
        }
    }
    for (const auto& [file, hash] : candidates) {
        if (auto binaries = PipelineBinaryCache::Load(file, global, pipeline, hash)) {
            return binaries;
        }
    }
    return std::nullopt;
}
} // namespace

void ReportPipelineBinaryCache() {
    const auto hits = binary_hits.load();
    const auto misses = binary_misses.load();
    // gow3: what the shared binaries did, at the end of the same line (the start is parsed).
    char shared[400] = "";
    int at = 0;
    if (shared_uses.load() || shared_rewritten.load()) {
        at = std::snprintf(shared, sizeof(shared),
                           "; %llu restored from a binary that is kept once, %llu files rewritten "
                           "without their copy of it",
                           static_cast<unsigned long long>(shared_uses.load()),
                           static_cast<unsigned long long>(shared_rewritten.load()));
    }
    if (from_shaders.load()) {
        at += std::snprintf(shared + at, sizeof(shared) - at,
                            "; %llu made from their shaders with their file left alone (%.3f ms "
                            "each), %llu of them when the game needed one",
                            static_cast<unsigned long long>(from_shaders.load()),
                            from_shaders_ns.load() / 1e6 / from_shaders.load(),
                            static_cast<unsigned long long>(game_from_shaders.load()));
    }
    if (not_made_on_disk.load()) {
        std::snprintf(shared + at, sizeof(shared) - at,
                      "; %llu not made: not kept and their binaries are on disk",
                      static_cast<unsigned long long>(not_made_on_disk.load()));
    }
    std::printf("Pipeline binary cache: %llu hits, %llu compiled, %llu rejected, %llu saved, "
                "%llu cache errors (restore %.3f ms, compile %.3f ms, file read %.3f ms each)%s\n",
                static_cast<unsigned long long>(hits), static_cast<unsigned long long>(misses),
                static_cast<unsigned long long>(binary_rejected.load()),
                static_cast<unsigned long long>(binary_saved.load()),
                static_cast<unsigned long long>(binary_errors.load()),
                binary_restore_ns.load() / 1e6 / std::max(u64{1}, binary_restore_calls.load()),
                binary_compile_ns.load() / 1e6 / std::max(u64{1}, binary_compile_calls.load()),
                binary_load_ns.load() / 1e6 / std::max(u64{1}, hits + misses), shared);
}

namespace PipelineBinaryCache {
void ForgetShared() {
    {
        std::scoped_lock lock{shared_mutex};
        shared_binaries.clear();
        shared_uses = 0;
        shared_rewritten = 0;
    }
    std::scoped_lock lock{from_shaders_mutex};
    from_shaders = 0;
    from_shaders_ns = 0;
    from_shaders_window = 0;
    from_shaders_window_ns = 0;
    from_shaders_slow_windows = 0;
    shaders_slow = false;
    shaders_proven = false;
    game_shaders_slow = false;
    game_window = 0;
    game_window_ns = 0;
    game_from_shaders = 0;
    not_made_on_disk = 0;
    shared_on_disk = -1;
    commit_tight = false;
}
u64 NotMadeOnDisk() {
    return not_made_on_disk.load();
}
bool OnDisk() {
    return thread_on_disk;
}
void SetTightCommit(bool tight) {
    commit_tight.store(tight, std::memory_order_relaxed);
}
ScopedPurpose::ScopedPurpose(Purpose purpose) : before{thread_purpose} {
    thread_purpose = purpose;
    thread_on_disk = false;
}
ScopedPurpose::~ScopedPurpose() {
    thread_purpose = before;
}
} // namespace PipelineBinaryCache

vk::ResultValue<vk::UniquePipeline> CreateCachedGraphicsPipeline(
    vk::Device device, vk::PipelineCache cache, const vk::GraphicsPipelineCreateInfo& info,
    const GraphicsPipelineKey& key, const vk::PipelineBinaryKeyKHR& global_key,
    const std::filesystem::path& directory) {
    using namespace PipelineBinaryCache;
    namespace Fallback = PipelineFallback;
    const auto& dispatch = VULKAN_HPP_DEFAULT_DISPATCHER;
    // gow3: the order in which a pipeline is tried, and what a failure does: vk_pipeline_fallback.h.
    auto& fallback = Fallback::g_state;
    // A driver that fails pipelines whose binaries are captured gets none in this session.
    const bool enabled = global_key.keySize && EmulatorSettings.IsPipelineCacheEnabled() &&
                         !fallback.capture.Off();
    const u64 key_hash = std::hash<GraphicsPipelineKey>{}(key);
    const std::string hash_name = fmt::format("{:#x}", key_hash);
    bool compiled_before = false;
    const bool again = Fallback::RefusedBefore(key_hash);
    // The driver's answer when the pipeline was already tried with no cache of ours (FromShaders).
    std::optional<vk::Result> plain_answer;
    const auto create = [&](vk::PipelineCache used_cache, const auto& used_info,
                            Fallback::Variant variant, bool counted = true) {
        const bool restored = variant == Fallback::Variant::Restore;
        const u32 attempts =
            Fallback::Attempts(variant, !restored && !compiled_before, fallback.ManyRejected(),
                               Fallback::t_preload, again);
        compiled_before |= !restored;
        const auto once = [&]() -> vk::ResultValue<vk::UniquePipeline> {
            if (Fallback::TestFails(variant, key_hash)) {
                // GOW3_PIPELINE_FAIL_TEST: the driver is not asked.
                return {vk::Result::eErrorInitializationFailed, vk::UniquePipeline{}};
            }
            return device.createGraphicsPipelineUnique(used_cache, used_info);
        };
        const auto started = std::chrono::steady_clock::now();
        auto result = once();
        for (u32 attempt = 1; RetryPipelineCreation(result.result, attempt, "graphics",
                                                    Fallback::Name(variant), attempts);
             ++attempt) {
            result = once();
        }
        const auto ns = u64(std::chrono::duration_cast<std::chrono::nanoseconds>(
                                std::chrono::steady_clock::now() - started)
                                .count());
        extern std::atomic<u64> g_gow3_pipeline_driver_ns;
        g_gow3_pipeline_driver_ns += ns;
        extern std::atomic<u64> g_gow3_driver_pipelines_created;
        g_gow3_driver_pipelines_created.fetch_add(1, std::memory_order_relaxed);
        if (enabled && counted) {
            (restored ? binary_restore_ns : binary_compile_ns) += ns;
            ++(restored ? binary_restore_calls : binary_compile_calls);
        }
        return result;
    };
    // The last way: from the shaders with no cache of ours, so that a saved cache the driver
    // chokes on cannot be the reason. `failed`: the way that failed before it.
    const auto plain = [&](Fallback::Variant failed, vk::Result failed_result) {
        if (plain_answer) {
            // Tried this way before the others in this call, and the driver said no.
            return vk::ResultValue<vk::UniquePipeline>{*plain_answer, vk::UniquePipeline{}};
        }
        auto result = create(nullptr, info, Fallback::Variant::Plain);
        if (result.result == vk::Result::eSuccess) {
            Fallback::LogRebuilt("graphics", hash_name, failed, vk::to_string(failed_result),
                                 Fallback::Variant::Plain, false);
        }
        return result;
    };
    // Without pipeline binaries: with the driver's VkPipelineCache, then without it.
    const auto cached_then_plain = [&] {
        auto result = create(cache, info, Fallback::Variant::Cached);
        return result.result == vk::Result::eSuccess
                   ? std::move(result)
                   : plain(Fallback::Variant::Cached, result.result);
    };
    if (!enabled) {
        return cached_then_plain();
    }
    SCOPE_EXIT {
        const auto count = binary_hits.load() + binary_misses.load();
        if (count && count % 256 == 0) {
            ReportPipelineBinaryCache();
        }
    };
    const auto global = BinaryKey(global_key);
    vk::PipelineCreateFlags2CreateInfoKHR flags{
        .pNext = info.pNext,
        .flags = vk::PipelineCreateFlags2{static_cast<VkPipelineCreateFlags>(info.flags)} |
                 vk::PipelineCreateFlagBits2::eCaptureDataKHR,
    };
    auto captured_info = info;
    captured_info.pNext = &flags;
    vk::PipelineCreateInfoKHR key_info{.pNext = &captured_info};
    vk::PipelineBinaryKeyKHR pipeline_key;
    const auto key_started = std::chrono::steady_clock::now();
    const auto key_result = GetPipelineKey(device, &key_info, &pipeline_key);
    binary_key_ns += ElapsedNs(key_started);
    if (key_result != vk::Result::eSuccess ||
        !ValidKey(global) || !ValidKey(BinaryKey(pipeline_key))) {
        ++binary_errors;
        ++binary_misses;
        return cached_then_plain();
    }
    const auto pipeline_id = BinaryKey(pipeline_key);
    std::string name;
    for (const auto byte : pipeline_id) {
        name += fmt::format("{:02x}", byte);
    }
    // The driver key identifies the pipeline independently of emulator draw-state keys.
    const auto file = directory / (name + ".bin");
    // gow3 (RAM5): a file of an older cache still has its own copy of the binary that every
    // pipeline holds (2 MiB a file on NVIDIA, 21 GiB for 10,660 of them). A pipeline that is
    // not restored from its file (below) would leave it so for good: the file is written again
    // as a reference here, once, without the driver.
    const auto shrink_old_file = [&] {
        std::error_code ec;
        if (!SharedBinariesOn() || std::filesystem::file_size(file, ec) < SharedBinaryBytes || ec) {
            return;
        }
        // The file keeps its tag (this driver's, or none: a file from before the tags): it is
        // not given to the driver here, so nothing new is known about it.
        u64 tag = Fallback::DriverTag();
        auto old = Load(file, global, pipeline_id, tag);
        if (!old) {
            tag = 0;
            old = Load(file, global, pipeline_id, tag);
        }
        if (!old) {
            return;
        }
        bool changed = false;
        const auto for_file = ForFile(directory, global, *old, changed);
        if (changed && Save(file, Encode(global, pipeline_id, tag, for_file))) {
            ++shared_rewritten;
        }
    };
    std::vector<VkPipelineBinaryKHR> handles;
    const auto destroy = [&] {
        for (auto handle : handles) {
            if (handle) {
                dispatch.vkDestroyPipelineBinaryKHR(device, handle, nullptr);
            }
        }
        handles.clear();
    };
    SCOPE_EXIT { destroy(); };
    // gow3: a file carries the GPU and driver version it was made with (0 in files from before):
    // one of another driver version is not given to the driver, whatever its global key says.
    const u64 driver_tag = Fallback::DriverTag();
    bool restore_rejected = false, dropped = false;
    vk::Result restore_answer = vk::Result::eSuccess;
    try {
        // gow3 (RAM5): a pipeline the preload does not keep and whose binaries are on disk is
        // not made: there is nothing left to fill (PipelineBinaryCache::Purpose).
        if (thread_purpose == PipelineBinaryCache::Purpose::Fill && RestoreRule() == 0) {
            std::error_code ec;
            if (std::filesystem::is_regular_file(file, ec)) {
                ++not_made_on_disk;
                thread_on_disk = true;
                shrink_old_file();
                return vk::ResultValue<vk::UniquePipeline>{vk::Result::eSuccess,
                                                           vk::UniquePipeline{}};
            }
        }
        // A pipeline that stays alive and has its file is made from its shaders: nothing to
        // capture or write, and it holds about 2 MiB less than a restored one.
        if (FromShaders(directory)) {
            std::error_code ec;
            if (std::filesystem::is_regular_file(file, ec)) {
                const auto started = std::chrono::steady_clock::now();
                auto result = create(nullptr, info, Fallback::Variant::Plain, false);
                if (result.result == vk::Result::eSuccess) {
                    NoteFromShaders(ElapsedNs(started));
                    thread_on_disk = true;
                    shrink_old_file();
                    return result;
                }
                // The driver refused: the other ways follow (its binaries, then a compile with
                // the binaries captured); this way is not asked again at the end.
                plain_answer = result.result;
            }
        }
        const auto load_started = std::chrono::steady_clock::now();
        std::optional<std::vector<Binary>> binaries;
        // (After many rejected binaries in a row none is restored: Fallback::State::restore.)
        if (!fallback.restore.Off()) {
            binaries = Load(file, global, pipeline_id, driver_tag, true);
            if (!binaries) {
                binaries = LoadLegacyBinary(directory, name, global, pipeline_id);
                if (binaries) {
                    Save(file, Encode(global, pipeline_id, driver_tag, *binaries));
                }
            }
        }
        binary_load_ns += ElapsedNs(load_started);
        if (binaries) {
            // gow3: `used` is what the pipeline is restored from, in the file's order. The small
            // binaries get handles of this call's own, made together as before; a large binary
            // or a reference gets the handle that all its pipelines share (LargeHandle).
            const auto handles_started = std::chrono::steady_clock::now();
            std::vector<VkPipelineBinaryKHR> used(binaries->size(), VK_NULL_HANDLE);
            std::vector<size_t> own, large;
            for (size_t i = 0; i < binaries->size(); ++i) {
                const auto& binary = (*binaries)[i];
                const bool is_large = binary.Shared() ||
                                      (binary.data.size() >= SharedBinaryBytes && SharedBinariesOn());
                (is_large ? large : own).push_back(i);
            }
            std::vector<VkPipelineBinaryKeyKHR> keys(own.size());
            std::vector<VkPipelineBinaryDataKHR> data(own.size());
            for (size_t n = 0; n < own.size(); ++n) {
                auto& binary = (*binaries)[own[n]];
                keys[n].sType = VK_STRUCTURE_TYPE_PIPELINE_BINARY_KEY_KHR;
                keys[n].keySize = u32(binary.key.size());
                std::ranges::copy(binary.key, keys[n].key);
                data[n] = {binary.data.size(), binary.data.data()};
            }
            VkPipelineBinaryKeysAndDataKHR stored{u32(keys.size()), keys.data(), data.data()};
            VkPipelineBinaryCreateInfoKHR binary_info{
                VK_STRUCTURE_TYPE_PIPELINE_BINARY_CREATE_INFO_KHR};
            binary_info.pKeysAndDataInfo = &stored;
            handles.resize(keys.size());
            VkPipelineBinaryHandlesInfoKHR output{
                VK_STRUCTURE_TYPE_PIPELINE_BINARY_HANDLES_INFO_KHR};
            output.pipelineBinaryCount = u32(handles.size());
            output.pPipelineBinaries = handles.data();
            auto handles_result =
                own.empty() ? VK_SUCCESS
                            : dispatch.vkCreatePipelineBinariesKHR(device, &binary_info, nullptr,
                                                                   &output);
            for (size_t n = 0; n < own.size(); ++n) {
                used[own[n]] = handles[n];
            }
            bool inline_large = false;
            for (size_t n = 0; n < large.size() && handles_result == VK_SUCCESS; ++n) {
                const auto& binary = (*binaries)[large[n]];
                inline_large |= !binary.Shared();
                const u64 hash = binary.Shared()
                                     ? binary.shared_hash
                                     : XXH3_64bits(binary.data.data(), binary.data.size());
                bool owned = false;
                used[large[n]] = LargeHandle(device, directory, global, binary, hash, owned);
                if (!used[large[n]]) {
                    handles_result = VK_ERROR_UNKNOWN;
                } else if (owned) {
                    handles.push_back(used[large[n]]);
                }
            }
            binary_handles_ns += ElapsedNs(handles_started);
            if (handles_result == VK_SUCCESS) {
                VkPipelineBinaryInfoKHR restored{VK_STRUCTURE_TYPE_PIPELINE_BINARY_INFO_KHR};
                restored.pNext = &flags;
                restored.binaryCount = u32(used.size());
                restored.pPipelineBinaries = used.data();
                // CAPTURE_DATA is only for compilation, never for binary-backed creation.
                flags.flags =
                    vk::PipelineCreateFlags2{static_cast<VkPipelineCreateFlags>(info.flags)};
                auto restored_info = info;
                restored_info.pNext = &restored;
                auto result = create(nullptr, restored_info, Fallback::Variant::Restore);
                if (result.result == vk::Result::eSuccess) {
                    ++binary_hits;
                    thread_on_disk = true;
                    fallback.restore.Ok();
                    // gow3: a file that still has its own copy of a shared binary is written
                    // again without it (an older cache: 2 MiB a pipeline on NVIDIA). The driver
                    // has just taken these binaries: the file gets this driver's tag.
                    if (inline_large) {
                        bool changed = false;
                        const auto for_file = ForFile(directory, global, *binaries, changed);
                        if (changed &&
                            Save(file, Encode(global, pipeline_id, driver_tag, for_file))) {
                            ++shared_rewritten;
                        }
                    }
                    return result;
                }
                restore_answer = result.result;
            } else {
                restore_answer = static_cast<vk::Result>(handles_result);
            }
            ++binary_rejected;
            destroy();
            // gow3: the driver rejected this pipeline's saved binaries. The entry is dropped
            // (this one file, never the cache) and the pipeline is made from its shaders below,
            // which writes the file again.
            restore_rejected = true;
            std::error_code remove_error;
            dropped = std::filesystem::remove(file, remove_error);
        }
    } catch (const std::exception&) {
        ++binary_errors;
        destroy();
    }
    ++binary_misses;
    // gow3: a saved binary was rejected and the pipeline could then be made from its shaders:
    // the saved binary was what the driver did not take. Many of those in a row: no restore in
    // this session. A pipeline that no way can make says nothing about the saved binaries.
    const auto count_rejected_binary = [&] {
        if (restore_rejected && fallback.restore.Fail()) {
            LOG_WARNING(Render_Vulkan,
                        "gow3: the driver rejected {} saved pipelines in a row: in this "
                        "session no saved pipeline binary is used, every pipeline is made "
                        "from its shaders and its file is written again; {}",
                        fallback.restore.limit, Fallback::DriverText());
        }
    };
    flags.flags = vk::PipelineCreateFlags2{static_cast<VkPipelineCreateFlags>(info.flags)} |
                  vk::PipelineCreateFlagBits2::eCaptureDataKHR;
    auto result = create(nullptr, captured_info, Fallback::Variant::Capture);
    if (result.result != vk::Result::eSuccess) {
        ++binary_errors;
        auto last = plain(Fallback::Variant::Capture, result.result);
        if (last.result == vk::Result::eSuccess) {
            count_rejected_binary();
            if (fallback.capture.Fail()) {
                LOG_WARNING(Render_Vulkan,
                            "gow3: {} pipelines in a row failed with their binaries captured "
                            "and worked without: in this session no pipeline binaries are made "
                            "or used; {}",
                            fallback.capture.limit, Fallback::DriverText());
            }
        }
        return last;
    }
    fallback.capture.Ok();
    count_rejected_binary();
    if (restore_rejected) {
        Fallback::LogRebuilt("graphics", fmt::format("{} (file {}.bin)", hash_name, name),
                             Fallback::Variant::Restore, vk::to_string(restore_answer),
                             Fallback::Variant::Capture, dropped);
    }
    VkReleaseCapturedPipelineDataInfoKHR release{
        VK_STRUCTURE_TYPE_RELEASE_CAPTURED_PIPELINE_DATA_INFO_KHR};
    release.pipeline = *result.value;
    SCOPE_EXIT {
        if (dispatch.vkReleaseCapturedPipelineDataKHR(device, &release, nullptr) != VK_SUCCESS) {
            ++binary_errors;
        }
    };
    try {
        VkPipelineBinaryCreateInfoKHR binary_info{
            VK_STRUCTURE_TYPE_PIPELINE_BINARY_CREATE_INFO_KHR};
        binary_info.pipeline = *result.value;
        VkPipelineBinaryHandlesInfoKHR output{VK_STRUCTURE_TYPE_PIPELINE_BINARY_HANDLES_INFO_KHR};
        if (dispatch.vkCreatePipelineBinariesKHR(device, &binary_info, nullptr, &output) !=
                VK_SUCCESS ||
            !output.pipelineBinaryCount || output.pipelineBinaryCount > MaxBinaries) {
            ++binary_errors;
            return result;
        }
        handles.resize(output.pipelineBinaryCount);
        output.pPipelineBinaries = handles.data();
        if (dispatch.vkCreatePipelineBinariesKHR(device, &binary_info, nullptr, &output) !=
            VK_SUCCESS) {
            ++binary_errors;
            return result;
        }
        std::vector<Binary> binaries;
        size_t total_size = 0;
        for (const auto handle : handles) {
            VkPipelineBinaryDataInfoKHR data_info{VK_STRUCTURE_TYPE_PIPELINE_BINARY_DATA_INFO_KHR};
            data_info.pipelineBinary = handle;
            vk::PipelineBinaryKeyKHR binary_key;
            size_t size = 0;
            auto* raw_key = reinterpret_cast<VkPipelineBinaryKeyKHR*>(&binary_key);
            if (dispatch.vkGetPipelineBinaryDataKHR(device, &data_info, raw_key, &size, nullptr) !=
                    VK_SUCCESS ||
                !size || size > MaxFileSize || total_size + size > MaxFileSize ||
                !ValidKey(BinaryKey(binary_key))) {
                ++binary_errors;
                return result;
            }
            total_size += size;
            Binary binary{BinaryKey(binary_key), std::vector<u8>(size)};
            if (dispatch.vkGetPipelineBinaryDataKHR(device, &data_info, raw_key, &size,
                                                    binary.data.data()) != VK_SUCCESS ||
                size > binary.data.size()) {
                ++binary_errors;
                return result;
            }
            binary.key = BinaryKey(binary_key);
            binary.data.resize(size);
            binaries.push_back(std::move(binary));
        }
        bool shared_any = false;
        const auto encoded = Encode(global, pipeline_id, driver_tag,
                                    ForFile(directory, global, binaries, shared_any));
        if (Save(file, encoded)) {
            ++binary_saved;
            thread_on_disk = true;
        } else {
            ++binary_errors;
        }
    } catch (const std::exception&) {
        ++binary_errors;
    }
    return result;
}

// gow3: GOW3_PARALLEL_WARMUP=1. The cache store is still read and the shader modules created in
// order on the calling thread (program_cache and its permutation checks are not thread-safe);
// only the pipeline objects, the slow part, are built here. The runtime compiler builds
// pipelines on worker threads the same way (vk_pipeline_cache.cpp).
// gow3: which preloaded pipelines stay alive (memory; vk_warmup_memory.h).
static Warmup::KeepGate g_warmup_gate;
static std::atomic<u32> g_warmup_filled{0};
// gow3 (RAM5): what the record reader (one thread) is reading now; each job takes a copy. Whether
// the game drew with the pipeline in an earlier session (the use file: Warmup::SmallStepFor), and
// the record's name when it is not yet in the list of records that are on disk (else empty).
static bool g_warmup_used_phase = false;
static std::string g_warmup_record;

struct PipelineCache::WarmupPool {
    explicit WarmupPool(u32 count, bool low_priority = false) {
        for (u32 i = 0; i < count; ++i) {
            threads.emplace_back([this, low_priority] {
                if (low_priority) {
                    Common::SetCurrentThreadName("GoW3:ShaderWarmup");
                    Common::SetCurrentThreadPriority(Common::ThreadPriority::Low);
                }
                Run();
            });
        }
    }
    ~WarmupPool() {
        {
            std::scoped_lock lock{mutex};
            jobs.clear(); // only the running ones finish
            closing = true;
        }
        cv.notify_all();
        for (auto& thread : threads) {
            thread.join();
        }
    }
    void Push(std::function<bool()> job) {
        {
            std::scoped_lock lock{mutex};
            jobs.push_back(std::move(job));
        }
        cv.notify_one();
    }
    /// Waits for every job; `tick` runs on this thread meanwhile (the loading screen).
    void Wait(const std::function<void()>& tick) {
        std::unique_lock lock{mutex};
        while (!jobs.empty() || running) {
            idle.wait_for(lock, std::chrono::milliseconds(50));
            lock.unlock();
            tick();
            lock.lock();
        }
    }
    /// Drops the queued jobs and waits for the running ones; the threads stay parked.
    void Drain() {
        std::unique_lock lock{mutex};
        jobs.clear();
        idle.wait(lock, [this] { return running == 0; });
    }
    bool Idle() {
        std::scoped_lock lock{mutex};
        return jobs.empty() && !running;
    }
    static u32 Threads() {
        const char* env = std::getenv("GOW3_PARALLEL_WARMUP");
        if (!env || !*env || *env == '0') {
            return 0;
        }
        const u32 cores = std::max(1u, std::thread::hardware_concurrency());
        return std::clamp(cores > 2 ? cores - 2 : 1u, 1u, 6u);
    }

    std::atomic<u32> built{0};
    std::atomic<u32> failed{0};
    std::atomic<u64> job_ns{0}; ///< summed over the threads
    size_t Queued() {
        std::scoped_lock lock{mutex};
        return jobs.size();
    }

private:
    void Run() {
        std::unique_lock lock{mutex};
        while (true) {
            cv.wait(lock, [this] { return closing || !jobs.empty(); });
            if (jobs.empty()) {
                return;
            }
            auto job = std::move(jobs.front());
            jobs.pop_front();
            ++running;
            lock.unlock();
            bool ok = false;
            const auto job_started = std::chrono::steady_clock::now();
            try {
                ok = job();
            } catch (const PipelineFallback::Rejected& rejected) {
                // gow3: the driver cannot make it (vk_pipeline_fallback.h): left out.
                PipelineFallback::NoteSkipped("preloaded", 0, rejected.what());
            } catch (const std::exception& e) {
                LOG_ERROR(Render_Vulkan, "gow3: warm-up pipeline failed: {}", e.what());
            } catch (...) {
                LOG_ERROR(Render_Vulkan, "gow3: warm-up pipeline failed");
            }
            (ok ? built : failed).fetch_add(1, std::memory_order_relaxed);
            job_ns += std::chrono::duration_cast<std::chrono::nanoseconds>(
                          std::chrono::steady_clock::now() - job_started)
                          .count();
            lock.lock();
            --running;
            idle.notify_all();
        }
    }

    std::mutex mutex;
    std::condition_variable cv, idle;
    std::deque<std::function<bool()>> jobs;
    std::vector<std::thread> threads;
    u32 running = 0;
    bool closing = false;
};

u32 ShaderBinaryVersionInUse() {
    return CurrentShaderBinaryVersion();
}

void RegisterPipelineData(const ComputePipelineKey& key,
                          ComputePipeline::SerializationSupport& sdata) {
    if (!Storage::DataBase::Instance().IsOpened()) {
        return;
    }

    Serialization::Archive ar{};
    Serialization::Writer pldata{ar};

    pldata.Write(CurrentPipelineKeyVersion());
    pldata.Write(u32{1}); // compute

    key.Serialize(ar);
    sdata.Serialize(ar);

    Storage::DataBase::Instance().Save(Storage::BlobType::PipelineKey,
                                       fmt::format("c_{:#018x}", key.value), ar.TakeOff());
}

void RegisterPipelineData(const GraphicsPipelineKey& key, u64 hash,
                          GraphicsPipeline::SerializationSupport& sdata) {
    if (!Storage::DataBase::Instance().IsOpened()) {
        return;
    }

    Serialization::Archive ar{};
    Serialization::Writer pldata{ar};

    pldata.Write(CurrentPipelineKeyVersion());
    pldata.Write(u32{0}); // graphics

    key.Serialize(ar);
    sdata.Serialize(ar);

    Storage::DataBase::Instance().Save(Storage::BlobType::PipelineKey,
                                       fmt::format("g_{:#018x}", hash), ar.TakeOff());
}

void RegisterShaderMeta(const Shader::Info& info,
                        const std::optional<Shader::Gcn::FetchShaderData>& fetch_shader_data,
                        const Shader::StageSpecialization& spec, size_t perm_hash,
                        size_t perm_idx) {
    if (!Storage::DataBase::Instance().IsOpened()) {
        return;
    }

    Serialization::Archive ar;
    Serialization::Writer meta{ar};

    meta.Write(Serialization::ShaderMetaVersion);
    meta.Write(ShaderBinaryNames::MetaBinaryVersion(CurrentShaderBinaryVersion(),
                                                    SoftShadowVariant(info.pgm_hash),
                                                    LightTileVariant(info.pgm_hash)));

    meta.Write(perm_hash);
    meta.Write(perm_idx);

    spec.Serialize(ar);
    info.Serialize(ar);

    Storage::DataBase::Instance().Save(Storage::BlobType::ShaderMeta,
                                       fmt::format("{:#018x}", perm_hash), ar.TakeOff());
}

bool SoftShadowVariant(u64 pgm_hash) {
    return Shader::Toggles::SoftShadowEdges() &&
           Shader::Optimization::ShadowFilter::IsSoftShadowShader(pgm_hash);
}

bool LightTileVariant(u64 pgm_hash) {
    return Shader::Toggles::LightTileBoundsFix() &&
           Shader::Optimization::LightTile::IsClassifyShader(pgm_hash);
}

namespace {
// gow3: set when LoadShaderMeta refuses a soft shadow shader's meta only because it belongs to the
// other position of the switch. The precompile keeps such pipeline records instead of removing them
// as stale, so the pipelines are found again when the switch is turned back (SOFTSHADOW-CACHE-14.md).
thread_local bool g_meta_other_soft_setting = false;
} // namespace

std::string ShaderBinaryName(u64 pgm_hash, size_t perm_idx) {
    return fmt::format("{:#018x}_{}{}", pgm_hash, perm_idx, SoftShadowVariant(pgm_hash) ? "s" : "");
}

void RegisterShaderBinary(std::vector<u32>&& spv, u64 pgm_hash, size_t perm_idx) {
    if (!Storage::DataBase::Instance().IsOpened()) {
        return;
    }

    Storage::DataBase::Instance().Save(Storage::BlobType::ShaderBinary,
                                       ShaderBinaryName(pgm_hash, perm_idx), std::move(spv));
}

bool LoadShaderMeta(Serialization::Archive& ar, Shader::Info& info,
                    std::optional<Shader::Gcn::FetchShaderData>& fetch_shader_data,
                    Shader::StageSpecialization& spec, size_t& perm_idx) {
    Serialization::Reader meta{ar};

    u32 meta_version{};
    meta.Read(meta_version);
    if (meta_version != Serialization::ShaderMetaVersion) {
        return false;
    }

    u32 binary_version{};
    meta.Read(binary_version);
    // gow3: a soft shadow shader's meta carries the switch's bit as well (MetaBinaryVersion); which
    // of the two this one needs is known once its program hash is read below.
    const u32 cache_version = CurrentShaderBinaryVersion();
    if (binary_version != cache_version &&
        binary_version != ShaderBinaryNames::MetaBinaryVersion(cache_version, true) &&
        binary_version != ShaderBinaryNames::MetaBinaryVersion(cache_version, false, true)) {
        return false;
    }

    u64 perm_hash_ar{};
    meta.Read(perm_hash_ar);
    meta.Read(perm_idx);

    spec.Deserialize(ar);
    info.Deserialize(ar);
    // A plain meta is never taken for a soft binary, or the other way round (their specialization
    // and resources differ): that variant is compiled at a new index instead.
    if (binary_version != ShaderBinaryNames::MetaBinaryVersion(cache_version,
                                                               SoftShadowVariant(info.pgm_hash),
                                                               LightTileVariant(info.pgm_hash))) {
        if (Shader::Optimization::ShadowFilter::IsSoftShadowShader(info.pgm_hash)) {
            g_meta_other_soft_setting = true;
        }
        return false;
    }

    // Motion vertex shaders embed session-local buffer device addresses. They must be
    // recompiled for the current allocation, never loaded from a previous process, unless
    // the loader moves them to this session's addresses (gow3_motion_preload.h).
    if (info.hw_stage == Shader::HwStage::Vertex && spec.runtime_info.hw.vs.motion_vectors &&
        !Vulkan::MotionPreload::accept) {
        return false;
    }

    fetch_shader_data = spec.fetch_shader_data;
    return true;
}

bool ReadLightTileMeta(Serialization::Archive& ar, Shader::Info& info,
                       Shader::StageSpecialization& spec, size_t& perm_idx, bool& other) {
    Serialization::Reader meta{ar};

    u32 meta_version{};
    meta.Read(meta_version);
    if (meta_version != Serialization::ShaderMetaVersion) {
        return false;
    }
    u32 binary_version{};
    meta.Read(binary_version);
    const u32 cache_version = CurrentShaderBinaryVersion();
    const bool written_fixed =
        binary_version == ShaderBinaryNames::MetaBinaryVersion(cache_version, false, true);
    if (!written_fixed && binary_version != cache_version) {
        return false;
    }
    u64 perm_hash_ar{};
    meta.Read(perm_hash_ar);
    meta.Read(perm_idx);
    spec.Deserialize(ar);
    info.Deserialize(ar);
    if (!Shader::Optimization::LightTile::IsClassifyShader(info.pgm_hash)) {
        return false;
    }
    other = written_fixed != Shader::Toggles::LightTileBoundsFix();
    return true;
}

void ComputePipelineKey::Serialize(Serialization::Archive& ar) const {
    Serialization::Writer key{ar};
    key.Write(value);
}

bool ComputePipelineKey::Deserialize(Serialization::Archive& ar) {
    Serialization::Reader key{ar};
    key.Read(value);
    return true;
}

void ComputePipeline::SerializationSupport::Serialize(Serialization::Archive& ar) const {
    // Nothing here yet
    return;
}

bool ComputePipeline::SerializationSupport::Deserialize(Serialization::Archive& ar) {
    // Nothing here yet
    return true;
}

bool PipelineCache::LoadComputePipeline(Serialization::Archive& ar) {
    compute_key.Deserialize(ar);

    ComputePipeline::SerializationSupport sdata{};
    sdata.Deserialize(ar);

    std::vector<u8> meta_blob;
    Storage::DataBase::Instance().Load(Storage::BlobType::ShaderMeta,
                                       fmt::format("{:#018x}", compute_key.value), meta_blob);
    if (meta_blob.empty()) {
        return false;
    }

    Serialization::Archive meta_ar{std::move(meta_blob)};

    if (!LoadPipelineStage(meta_ar, 0)) {
        return false;
    }

    const auto [it, is_new] = compute_pipelines.try_emplace(compute_key);
    ASSERT(is_new);

    if (warmup_pool) {
        // The slot stays null until WarmUp moves the built pipeline in (the map may rehash).
        warmup_pool->Push([this, key = compute_key, info = sel.infos[0], module = sel.modules[0],
                           sdata, used = g_warmup_used_phase]() mutable {
            if (g_warmup_gate.Stopped()) {
                // The small warm-up ran out of memory to use (Warmup::KeepGate): built in game.
                g_warmup_gate.CountLeft(true);
                ++g_warmup_filled;
                return true;
            }
            auto pipeline = std::make_unique<ComputePipeline>(instance, scheduler, desc_heap,
                                                              profile, *pipeline_cache, key, *info,
                                                              module, sdata, true);
            if (!g_warmup_gate.Keep(used)) {
                // Built for the driver's pipeline cache only (memory: see Warmup::KeepGate).
                pipeline.reset();
                ++g_warmup_filled;
                return true;
            }
            std::scoped_lock lock{warmup_results_mutex};
            warmup_compute.emplace_back(key, std::move(pipeline));
            return true;
        });
    } else {
        try {
            it.value() = std::make_unique<ComputePipeline>(
                instance, scheduler, desc_heap, profile, *pipeline_cache, compute_key,
                *sel.infos[0], sel.modules[0], sdata, true);
        } catch (const PipelineFallback::Rejected& rejected) {
            // gow3: the driver cannot make it: the record stays, the slot goes, and the game
            // makes the pipeline again if it needs it.
            PipelineFallback::NoteSkipped("preloaded", 0, rejected.what());
            compute_pipelines.erase(compute_key);
        }
    }

    sel.infos.fill(nullptr);
    sel.modules.fill(nullptr);

    return true;
}

void GraphicsPipelineKey::Serialize(Serialization::Archive& ar) const {
    Serialization::Writer key{ar};

    key.Write(this, sizeof(*this));
}

bool GraphicsPipelineKey::Deserialize(Serialization::Archive& ar) {
    Serialization::Reader key{ar};

    key.Read(this, sizeof(*this));
    return true;
}

void GraphicsPipeline::SerializationSupport::Serialize(Serialization::Archive& ar) const {
    Serialization::Writer sdata{ar};

    sdata.Write(&vertex_attributes, sizeof(vertex_attributes));
    sdata.Write(&vertex_bindings, sizeof(vertex_bindings));
    sdata.Write(&divisors, sizeof(divisors));
    sdata.Write(multisampling);
    sdata.Write(tcs);
    sdata.Write(tes);
}

bool GraphicsPipeline::SerializationSupport::Deserialize(Serialization::Archive& ar) {
    Serialization::Reader sdata{ar};

    sdata.Read(&vertex_attributes, sizeof(vertex_attributes));
    sdata.Read(&vertex_bindings, sizeof(vertex_bindings));
    sdata.Read(&divisors, sizeof(divisors));
    sdata.Read(multisampling);
    sdata.Read(tcs);
    sdata.Read(tes);
    return true;
}

bool PipelineCache::LoadGraphicsPipeline(Serialization::Archive& ar) {
    sel.graphics_key.Deserialize(ar);

    GraphicsPipeline::SerializationSupport sdata{};
    sdata.Deserialize(ar);

    for (int stage_idx = 0; stage_idx < MaxShaderStages; ++stage_idx) {
        const auto& hash = sel.graphics_key.stage_hashes[stage_idx];
        if (!hash) {
            continue;
        }

        std::vector<u8> meta_blob;
        Storage::DataBase::Instance().Load(Storage::BlobType::ShaderMeta,
                                           fmt::format("{:#018x}", hash), meta_blob);
        if (meta_blob.empty()) {
            return false;
        }

        Serialization::Archive meta_ar{std::move(meta_blob)};

        if (!LoadPipelineStage(meta_ar, stage_idx)) {
            if (warmup_motion_program) {
                auto key = sel.graphics_key;
                key.stage_hashes[stage_idx] = warmup_motion_program;
                warmup_motion_identity = std::hash<GraphicsPipelineKey>{}(key);
            }
            return false;
        }
    }

    const auto [it, is_new] = graphics_pipelines.try_emplace(sel.graphics_key);
    ASSERT(is_new);

    if (warmup_pool) {
        warmup_pool->Push([this, key = sel.graphics_key, infos = sel.infos,
                           runtime_infos = sel.runtime_infos, fetch = sel.fetch_shader,
                           modules = sel.modules, sdata, used = g_warmup_used_phase,
                           record = g_warmup_record]() mutable {
            if (g_warmup_gate.Stopped()) {
                g_warmup_gate.CountLeft(true);
                ++g_warmup_filled;
                return true;
            }
            // gow3 (RAM5): whether it is kept is decided before it is made, so a kept one can
            // be made the way that holds the least memory (PipelineBinaryCache::Purpose).
            const bool keep = g_warmup_gate.Keep(used);
            const PipelineBinaryCache::ScopedPurpose purpose{
                keep ? PipelineBinaryCache::Purpose::Keep : PipelineBinaryCache::Purpose::Fill};
            auto pipeline = std::make_unique<GraphicsPipeline>(
                instance, scheduler, desc_heap, profile, key, *pipeline_cache, infos,
                runtime_infos, fetch, modules, sdata, true);
            // Its binaries are on disk now: a small warm-up of a later start reads it no more.
            if (PipelineBinaryCache::OnDisk()) {
                g_warmup_gate.NoteFilled(std::move(record));
            }
            if (!keep) {
                pipeline.reset();
                ++g_warmup_filled;
                return true;
            }
            std::scoped_lock lock{warmup_results_mutex};
            warmup_graphics.emplace_back(key, std::move(pipeline));
            return true;
        });
    } else {
        const PipelineBinaryCache::ScopedPurpose purpose{PipelineBinaryCache::Purpose::Keep};
        try {
            it.value() = std::make_unique<GraphicsPipeline>(
                instance, scheduler, desc_heap, profile, sel.graphics_key, *pipeline_cache,
                sel.infos, sel.runtime_infos, sel.fetch_shader, sel.modules, sdata, true);
        } catch (const PipelineFallback::Rejected& rejected) {
            // gow3: as for the compute pipeline above.
            PipelineFallback::NoteSkipped("preloaded", 0, rejected.what());
            graphics_pipelines.erase(sel.graphics_key);
        }
    }

    sel.infos.fill(nullptr);
    sel.modules.fill(nullptr);
    sel.fetch_shader.reset();

    return true;
}

bool PipelineCache::LoadPipelineStage(Serialization::Archive& ar, size_t stage) {
    auto program = std::make_unique<Program>();
    Shader::StageSpecialization spec{};
    spec.info = &program->info;
    size_t perm_idx{};
    // gow3: only a stage with a fetch shader sets the pipeline's (as bind_stage does when
    // compiling). Stages load in order, so the geometry stage of an ES+GS pipeline used to
    // overwrite the export stage's fetch shader with none: no vertex buffers were bound and
    // the ES read an unfed input (Killzone's stream-out decal geometry came out as garbage,
    // so bullet holes never found a surface).
    std::optional<Shader::Gcn::FetchShaderData> stage_fetch;
    // gow3: a motion vertex shader is accepted here and rebased below (gow3_motion_preload.h).
    MotionPreload::accept = MotionPreload::Enabled();
    const bool meta_loaded = LoadShaderMeta(ar, program->info, stage_fetch, spec, perm_idx);
    MotionPreload::accept = false;
    if (!meta_loaded) {
        // gow3: refused for the addresses it embeds, not because the record is stale.
        if (program->info.hw_stage == Shader::HwStage::Vertex &&
            spec.runtime_info.hw.vs.motion_vectors) {
            warmup_motion_program = program->info.pgm_hash;
        }
        return false;
    }
    // GOW3_SERIALIZED_FETCH_FIX=0 restores the old overwrite (for A/B tests).
    static const bool keep_fetch = [] {
        const char* env = std::getenv("GOW3_SERIALIZED_FETCH_FIX");
        return !(env && env[0] == '0');
    }();
    if (stage_fetch || !keep_fetch) {
        sel.fetch_shader = std::move(stage_fetch);
    }

    std::vector<u32> spv{};
    Storage::DataBase::Instance().Load(Storage::BlobType::ShaderBinary,
                                       ShaderBinaryName(program->info.pgm_hash, perm_idx), spv);
    if (spv.empty()) {
        return false;
    }
    const bool motion = program->info.hw_stage == Shader::HwStage::Vertex &&
                        spec.runtime_info.hw.vs.motion_vectors;
    if (motion && !MotionPreload::Rebase(spv)) {
        ++MotionPreload::refused;
        warmup_motion_program = program->info.pgm_hash;
        return false;
    }

    // Permutation hash depends on shader variation index. To prevent collisions, we need insert it
    // at the exact position rather than append

    vk::ShaderModule module{};

    auto [it_pgm, new_program] = program_cache.try_emplace(program->info.pgm_hash);
    if (new_program) {
        module = CompileSPV(spv, instance.GetDevice());
        it_pgm.value() = std::move(program);
    } else {
        const auto& it = std::ranges::find(it_pgm.value()->modules, spec, &Program::Module::spec);
        if (it != it_pgm.value()->modules.end()) {
            // A matching permutation is valid only at its original index. A different index means
            // the store holds entries from more than one cache generation, so this pipeline is
            // left to compile at runtime.
            const auto idx = std::distance(it_pgm.value()->modules.begin(), it);
            if (perm_idx != idx) {
                LOG_WARNING(Render_Vulkan,
                            "Cached permutation {} of {}_{:x} conflicts with index {}, skipping "
                            "preload",
                            perm_idx, program->info.hw_stage, program->info.pgm_hash, idx);
                return false;
            }
            module = it->module;
        } else {
            module = CompileSPV(spv, instance.GetDevice());
        }
    }
    it_pgm.value()->InsertPermut(module, std::move(spec), perm_idx);
    if (motion) {
        ++MotionPreload::rebased;
    }

    sel.infos[stage] = &it_pgm.value()->info;
    sel.modules[stage] = module;

    return true;
}

// gow3 (RAM5): the game's own lookup of shaders that the warm-up left on disk (DiskProgram in
// vk_pipeline_cache.h).
namespace {
/// GOW3_DISK_PERMUTATIONS=0: the game compiles whatever the warm-up did not load, as before. An
/// archived cache cannot be read once the game runs.
bool DiskLookupOn() {
    static const bool on = [] {
        const char* env = std::getenv("GOW3_DISK_PERMUTATIONS");
        return !(env && env[0] == '0') && !EmulatorSettings.IsPipelineCacheArchived();
    }();
    return on;
}

/// What the lookup did (GPU thread only): one line when something new was found, at most every
/// 5 s or 64 finds.
struct DiskLookupCount {
    u32 programs = 0;     ///< programs that were not in memory and came from disk
    u32 permutations = 0; ///< permutations loaded from disk, the programs' first ones included
    u32 absent = 0;       ///< lookups in a program's files that found no match
    u32 metas = 0;
    u64 ns = 0;
    u64 worst_ns = 0;
    u32 reported = 0;
    std::chrono::steady_clock::time_point last{};
} g_disk_lookup;

void NoteDiskLookup(std::chrono::steady_clock::time_point started, bool found, bool new_program) {
    const auto now = std::chrono::steady_clock::now();
    const u64 ns = u64(std::chrono::duration_cast<std::chrono::nanoseconds>(now - started).count());
    auto& count = g_disk_lookup;
    count.ns += ns;
    count.worst_ns = std::max(count.worst_ns, ns);
    if (found) {
        ++count.permutations;
        count.programs += new_program ? 1 : 0;
    } else {
        ++count.absent;
    }
    if (count.permutations == count.reported ||
        (now - count.last < std::chrono::seconds(5) && count.permutations - count.reported < 64)) {
        return;
    }
    count.last = now;
    count.reported = count.permutations;
    std::printf("Shader lookup on disk: %u programs and %u variants in all were found there when "
                "the game needed them (%.2f ms a lookup, worst %.1f ms, %u metas read), %u lookups "
                "found nothing and the shader was compiled\n",
                count.programs, count.permutations,
                count.ns / 1e6 / double(count.permutations + count.absent), count.worst_ns / 1e6,
                count.metas, count.absent);
    std::fflush(stdout);
}
} // namespace

bool PipelineCache::CheckCacheProfile() {
    next_permutation.clear();
    disk_programs.clear();
    if (!EmulatorSettings.IsPipelineCacheEnabled()) {
        return false;
    }

    Storage::DataBase::Instance().Open();

    // gow3 (Linux): a cache with shaders that an earlier Linux build wrote in its own key layout
    // is rebuilt once, like one from another GPU (vk_key_layout.h). Never on Windows.
    auto& db = Storage::DataBase::Instance();
    const bool layout_checked =
        KeyLayout::Checked() && !EmulatorSettings.IsPipelineCacheArchived();
    const bool unmarked = layout_checked && !KeyLayout::IsCurrent(db.Folder());
    const bool other_layout = unmarked && (db.CountBlobs(Storage::BlobType::ShaderMeta) ||
                                           db.CountBlobs(Storage::BlobType::PipelineKey));

    // Check if cache is compatible
    std::vector<u8> profile_data{};
    Storage::DataBase::Instance().Load(Storage::BlobType::ShaderProfile, "profile", profile_data);
    if (profile_data.empty() && !other_layout) {
        Storage::DataBase::Instance().FinishPreload();
        if (unmarked) {
            KeyLayout::Mark(db.Folder());
        }

        profile_data.resize(sizeof(profile));
        std::memcpy(profile_data.data(), &profile, sizeof(profile));
        Storage::DataBase::Instance().Save(Storage::BlobType::ShaderProfile, "profile",
                                           std::move(profile_data));
        return false;
    }
    if (profile_data.size() != sizeof(Shader::Profile)) {
        LOG_WARNING(Render, "Pipeline cache profile has unexpected size ({} != {})",
                    profile_data.size(), sizeof(Shader::Profile));
    }
    Shader::Profile cached_profile{};
    if (profile_data.size() == sizeof(Shader::Profile)) {
        std::memcpy(&cached_profile, profile_data.data(), sizeof(cached_profile));
    }
    if (profile_data.size() != sizeof(Shader::Profile) || cached_profile != profile ||
        other_layout) {
        // gow3: upstream closed the cache for the session here, so it was never rewritten
        // and every later session compiled every shader again (stutters on each new area).
        // Start a fresh cache for this build and GPU instead.
        LOG_WARNING(Render, "Pipeline cache isn't compatible with current system: rebuilding it");
        if (other_layout) {
            std::printf("Shader cache: written by an earlier Linux build in another key layout: "
                        "it is rebuilt once\n");
            std::fflush(stdout);
        }
        Storage::DataBase::Instance().Clear();
        if (layout_checked) {
            KeyLayout::Mark(db.Folder());
        }
        Storage::DataBase::Instance().FinishPreload();
        profile_data.resize(sizeof(profile));
        std::memcpy(profile_data.data(), &profile, sizeof(profile));
        Storage::DataBase::Instance().Save(Storage::BlobType::ShaderProfile, "profile",
                                           std::move(profile_data));
        return false;
    }
    if (unmarked) {
        KeyLayout::Mark(db.Folder()); // no shader in it yet: what it gets is in this layout
    }
    // gow3: the indices the cache already holds, so permutations compiled in game never take one.
    // Soft shadow binaries ("_<index>s") count too: a plain variant compiled while the setting is
    // off must not take the index (and overwrite the meta) of a soft one, or the other way round.
    Storage::DataBase::Instance().ForEachBlobName(
        Storage::BlobType::ShaderBinary, [this](std::string_view name) {
            ShaderBinaryNames::Parsed parsed{};
            if (!ShaderBinaryNames::Parse(name, parsed)) {
                return;
            }
            auto& next = next_permutation[parsed.hash];
            next = std::max<size_t>(next, parsed.index + 1);
            // gow3 (RAM5): and the ones the game may load when it needs them: those of this
            // position of the soft shadow switch (ShaderBinaryName names no other).
            if (DiskLookupOn() && parsed.soft == SoftShadowVariant(parsed.hash)) {
                disk_programs[parsed.hash].indices.push_back(u32(parsed.index));
            }
        });
    std::printf("Pipeline cache: %zu programs on disk\n", next_permutation.size());
    return true;
}

size_t PipelineCache::NewPermutationIndex(const Program& program, u64 hash) const {
    // A program has at most one permutation in flight, and the one inserted at this index makes
    // modules.size() the next one, so nothing needs reserving (a refused queue retries the same).
    const auto it = next_permutation.find(hash);
    return std::max(program.modules.size(), it == next_permutation.end() ? 0 : it->second);
}

void PipelineCache::ReadDiskMetas(DiskProgram& disk, u64 hash, const Program* loaded) {
    if (disk.indices.empty()) {
        return;
    }
    std::ranges::sort(disk.indices);
    for (const u32 index : disk.indices) {
        if (loaded && index < loaded->modules.size() && loaded->modules[index].module) {
            continue; // the warm-up loaded this one
        }
        std::vector<u8> blob;
        Storage::DataBase::Instance().Load(Storage::BlobType::ShaderMeta,
                                           fmt::format("{:#018x}", HashCombine(hash, u64(index))),
                                           blob);
        ++g_disk_lookup.metas;
        if (blob.empty()) {
            continue;
        }
        auto info = std::make_unique<Shader::Info>();
        DiskProgram::Entry entry{.index = index};
        entry.spec.info = info.get();
        bool usable = false;
        try {
            // (A motion vertex shader is refused here: it is compiled for this session's buffers.)
            Serialization::Archive ar{std::move(blob)};
            std::optional<Shader::Gcn::FetchShaderData> fetch;
            size_t perm_idx{};
            usable = LoadShaderMeta(ar, *info, fetch, entry.spec, perm_idx) && perm_idx == index &&
                     info->pgm_hash == hash;
        } catch (const std::exception&) {
            // A meta that was cut off while it was written: the shader is compiled as before.
        }
        if (!usable) {
            continue;
        }
        if (!disk.info) {
            disk.info = std::move(info);
        }
        entry.spec.info = disk.info.get();
        disk.entries.push_back(std::move(entry));
    }
    disk.indices.clear();
}

bool PipelineCache::LoadDiskEntry(DiskProgram& disk, size_t at, u64 hash, Program& program) {
    auto entry = std::move(disk.entries[at]);
    disk.entries.erase(disk.entries.begin() + at);
    std::vector<u32> spv;
    Storage::DataBase::Instance().Load(Storage::BlobType::ShaderBinary,
                                       ShaderBinaryName(hash, entry.index), spv);
    if (spv.empty()) {
        return false;
    }
    const auto module = CompileSPV(spv, instance.GetDevice());
    entry.spec.info = &program.info;
    std::unique_lock lock{programs_mutex};
    program.InsertPermut(module, std::move(entry.spec), entry.index);
    return true;
}

bool PipelineCache::LoadDiskProgram(const Shader::ShaderParams& params,
                                    const Shader::RuntimeInfo& runtime_info,
                                    const Shader::Backend::Bindings& binding) {
    const auto found = disk_programs.find(params.hash);
    if (found == disk_programs.end() || background) {
        return false;
    }
    const auto started = std::chrono::steady_clock::now();
    auto& disk = found->second;
    ReadDiskMetas(disk, params.hash, nullptr);
    bool loaded = false;
    if (disk.info && !disk.entries.empty()) {
        // The program as the warm-up would have made it (its Info from a meta), and the
        // specialization of this draw as GetProgram works it out for a program it knows.
        auto program = std::make_unique<Program>();
        program->info = *disk.info;
        program->info_template = std::make_unique<Shader::Info>(*disk.info);
        auto& info = program->info;
        info.pgm_base = params.Base();
        info.user_data = params.user_data;
        info.RefreshFlatBuf();
        const auto spec = Shader::StageSpecialization(info, runtime_info, profile, binding);
        for (size_t at = 0; at < disk.entries.size(); ++at) {
            if (disk.entries[at].spec == spec) {
                loaded = LoadDiskEntry(disk, at, params.hash, *program);
                break;
            }
        }
        if (loaded) {
            std::unique_lock lock{programs_mutex};
            program_cache.emplace(params.hash, std::move(program));
        }
    }
    if (disk.entries.empty()) {
        disk_programs.erase(found);
    }
    NoteDiskLookup(started, loaded, true);
    return loaded;
}

bool PipelineCache::LoadDiskPermutation(Program& program, u64 hash,
                                        const Shader::StageSpecialization& spec) {
    const auto found = disk_programs.find(hash);
    if (found == disk_programs.end() || background) {
        return false;
    }
    const auto started = std::chrono::steady_clock::now();
    auto& disk = found->second;
    const bool read_now = !disk.indices.empty();
    ReadDiskMetas(disk, hash, &program);
    bool loaded = false;
    for (size_t at = 0; at < disk.entries.size(); ++at) {
        if (disk.entries[at].spec == spec) {
            loaded = LoadDiskEntry(disk, at, hash, program);
            break;
        }
    }
    if (disk.entries.empty()) {
        disk_programs.erase(found);
    }
    // (A program whose files were all loaded by the warm-up is no lookup: nothing was read.)
    if (loaded || read_now || disk_programs.contains(hash)) {
        NoteDiskLookup(started, loaded, false);
    }
    return loaded;
}

void PipelineCache::WarmUp(const std::function<void(u32, u32, const char*)>& progress) {
    if (progress) {
        progress(0, 0, "Reading the shader cache");
    }
    if (!CheckCacheProfile()) {
        return;
    }
    Storage::DataBase::Instance().StartPrefetch();
    SCOPE_EXIT {
        Storage::DataBase::Instance().StopPrefetch();
    };

    u32 num_pipelines{};
    u32 num_total_pipelines{};
    const u32 expected =
        u32(Storage::DataBase::Instance().CountBlobs(Storage::BlobType::PipelineKey));
    const auto started = std::chrono::steady_clock::now();
    PipelineBinaryCache::SetTightCommit(Warmup::SmallWarmup());
    // gow3 (RAM5): the records whose pipeline is on disk already (Warmup::ParseFilled). Every
    // preload adds to the list; the small warm-up does not read a listed record again unless the
    // game used its pipeline before (then it is kept ready).
    const bool track_uses = !EmulatorSettings.IsPipelineCacheArchived();
    // The list is this driver's: its tag has to be known before the first pipeline is made (it was
    // 0 here until then, so the list was never another driver's, and reading it again after the
    // preload, with the tag known, started it afresh).
    PipelineFallback::NoteDriver(instance);
    std::unordered_set<std::string> filled_before;
    if (track_uses) {
        for (auto& name : Warmup::LoadFilled(Storage::DataBase::Instance().Folder(),
                                             PipelineFallback::DriverTag())) {
            filled_before.insert(std::move(name));
        }
    }
    const auto save_filled = [&] {
        if (track_uses) {
            Warmup::AppendFilled(Storage::DataBase::Instance().Folder(),
                                 g_warmup_gate.TakeFilled());
        }
    };
    // gow3 (RAM5): the prepare pass (Warmup::PrepareWanted). With enough records that are not on
    // disk, this start builds them there and nothing else; the presenter then starts the game
    // again, which gets back all the memory this took.
    Warmup::PipelineUses uses;
    if (track_uses) {
        uses = Warmup::LoadUses(Storage::DataBase::Instance().Folder());
    }
    // The records the prepare pass is for: not listed as on disk, and not used by the game before.
    const auto count_unlisted = [&](const std::unordered_set<std::string>& listed) {
        std::unordered_set<std::string_view> used;
        for (const auto& [name, count] : uses) {
            used.insert(name);
        }
        u32 unlisted = 0;
        Storage::DataBase::Instance().ForEachBlobName(
            Storage::BlobType::PipelineKey, [&](std::string_view name) {
                unlisted += !used.contains(name) && !listed.contains(std::string(name));
            });
        return unlisted;
    };
    u32 unlisted_before = 0;
    if (track_uses && Warmup::PrepareIsAllowed()) {
        const auto& folder = Storage::DataBase::Instance().Folder();
        bool after_prepare = false;
        u32 floor = 0;
        Warmup::LoadPrepare(folder, after_prepare, floor);
        unlisted_before = count_unlisted(filled_before);
        if (Warmup::PrepareWanted(true, after_prepare, unlisted_before, floor)) {
            Warmup::StartPrepare();
            std::printf("Warm-up: prepare pass: %u of %u pipelines are not on disk yet and were "
                        "not used by the game before: this start builds for the disk and keeps "
                        "none (down to %llu MiB of free commit: it never takes the game's "
                        "memory), then the game starts again\n",
                        unlisted_before, expected,
                        static_cast<unsigned long long>(Warmup::g_small_stop_mib.load()));
        } else {
            if (after_prepare) {
                Warmup::SavePrepare(folder, false, floor);
            }
            std::printf("Warm-up: no prepare pass: %u of %u pipelines are not on disk yet and "
                        "were not used by the game before%s (one starts with %u more than the %u "
                        "the last one left)\n",
                        unlisted_before, expected,
                        after_prepare ? ", and this start follows a prepare pass" : "",
                        Warmup::PrepareMinRecords, floor);
        }
        std::fflush(stdout);
    }
    const bool prepare = Warmup::PreparePass();
    const bool small_fill = Warmup::SmallWarmup() && !Warmup::TinyWarmup();
    u32 on_disk_before = 0; // records the small warm-up did not read: listed
    if (const u64 pack_mib = TexturePack::ExpectedRamMiB()) {
        Warmup::SetPackExpectedMiB(pack_mib);
        std::printf("Pipeline warm-up: the texture pack is expected to take %llu MiB of RAM once the "
                    "game runs: the preload leaves %llu MiB free (kept for the game)\n",
                    static_cast<unsigned long long>(pack_mib),
                    static_cast<unsigned long long>(Warmup::RamReserveMiB()));
    }
    // (The small warm-up always builds on a pool thread: the inline path keeps every pipeline.)
    const u32 warmup_threads =
        WarmupPool::Threads() ? Warmup::ThreadsForMemory(WarmupPool::Threads())
                              : Warmup::SmallWarmup() ? 1 : 0;
    std::unique_ptr<WarmupPool> pool;
    if (warmup_threads) {
        pool = std::make_unique<WarmupPool>(warmup_threads);
        warmup_pool = pool.get();
    }
    // In parallel mode the screen follows the pipelines built, not the ones read.
    const char* stage =
        prepare ? "Preparing shaders (the game starts again when this is done)" : "Preparing shaders";
    u64 read_ns = 0; // the calling thread, inside the store loop (reads, modules, queueing)
    auto last_line = started;
    const auto report = [&] {
        const auto now = std::chrono::steady_clock::now();
        if (now - last_line >= std::chrono::seconds(5)) {
            last_line = now;
            save_filled();
            std::printf("Pipeline warm-up: %.0f s, %u read, %u built, %zu queued; reader busy "
                        "%.1f s, builders busy %.1f s\n",
                        std::chrono::duration<double>(now - started).count(),
                        num_total_pipelines, pool ? pool->built.load() : num_pipelines,
                        pool ? pool->Queued() : size_t{0}, read_ns / 1e9,
                        pool ? pool->job_ns.load() / 1e9 : 0.0);
            std::fflush(stdout);
        }
        if (progress) {
            const u32 done = pool ? pool->built + pool->failed : num_total_pipelines;
            progress(done, std::max(expected, num_total_pipelines), stage);
        }
    };

    // gow3: records that cannot be preloaded (older formats, missing or damaged shader data,
    // permutations of another cache generation) are removed once the walk is complete: they
    // were 97% of a long-played cache and made every precompile read them again. Pipelines
    // compiled in game are saved again under a fresh record.
    std::vector<std::string> stale;
    u32 damaged = 0;
    u32 other_soft_setting = 0; // records of the other soft shadow setting: kept

    // gow3: records of motion-vector pipelines cannot be preloaded either (their vertex shader
    // is compiled again in game, for this session's buffers) but hold the render state of a
    // pipeline the player uses: the newest copy of each is kept.
    std::unordered_map<u64, std::vector<std::string>> motion_records;
    // gow3 (RAM5): the tiny warm-up reads the pipelines the game used before and no more (the
    // reader's own flag: the jobs it has queued are still built).
    bool used_before_read = false;
    const auto wait_idle = [&] {
        while (pool && !pool->Idle()) {
            std::this_thread::sleep_for(std::chrono::milliseconds(2));
            report();
        }
    };
    const auto visit = [&](std::string_view name, std::vector<u8>&& data) {
            const bool listed = !filled_before.empty() && filled_before.contains(std::string(name));
            // gow3: the small warm-up (Warmup::SizeForCommit) reads a batch, waits for it to be
            // built, and reads no more once memory is short: the rest is for a later start or
            // the game. A pipeline that is on disk and that the game did not use is not read.
            if (Warmup::SmallWarmup()) {
                // (The tiny warm-up reads nothing past the ones the game used: a listed one of
                // the rest is on disk all the same, and the game loads it from there.)
                if (listed && (prepare || !g_warmup_used_phase) &&
                    (small_fill || used_before_read)) {
                    ++on_disk_before;
                    return;
                }
                while (pool && pool->Queued() >= Warmup::SmallBatch) {
                    std::this_thread::sleep_for(std::chrono::milliseconds(2));
                    report();
                }
                if (used_before_read ||
                    g_warmup_gate.StoppedForReader(wait_idle, num_total_pipelines)) {
                    g_warmup_gate.CountLeft(false);
                    return;
                }
            }
            g_warmup_record = listed ? std::string{} : std::string(name);
            ++num_total_pipelines;
            report();
            const auto read_started = std::chrono::steady_clock::now();
            SCOPE_EXIT {
                read_ns += std::chrono::duration_cast<std::chrono::nanoseconds>(
                               std::chrono::steady_clock::now() - read_started)
                               .count();
            };

            sel.infos.fill(nullptr);
            sel.modules.fill(nullptr);
            sel.fetch_shader.reset();
            warmup_motion_program = 0;
            warmup_motion_identity = 0;
            g_meta_other_soft_setting = false;
            bool result{};
            try {
                Serialization::Archive ar{std::move(data)};
                Serialization::Reader pldata{ar};

                u32 version{};
                pldata.Read(version);
                if (version == CurrentPipelineKeyVersion()) {
                    u32 is_compute{};
                    pldata.Read(is_compute);
                    result = is_compute ? LoadComputePipeline(ar) : LoadGraphicsPipeline(ar);
                }
            } catch (const std::exception& e) {
                if (++damaged <= 8) {
                    std::printf("Pipeline warm-up: damaged record %.*s skipped (%s)\n",
                                int(name.size()), name.data(), e.what());
                }
            }

            if (result) {
                ++num_pipelines;
            } else if (warmup_motion_identity) {
                motion_records[warmup_motion_identity].emplace_back(name);
            } else if (g_meta_other_soft_setting) {
                ++other_soft_setting;
            } else {
                stale.emplace_back(name);
            }
        };
    // gow3: the pipelines the player's game used most come first, so that they are the ones kept
    // when memory runs short (Warmup::KeepGate); then the rest of the store in its own order.
    std::unordered_set<std::string> visited;
    if (track_uses) {
        u32 sessions = 0;
        g_warmup_used_phase = true;
        SCOPE_EXIT {
            g_warmup_used_phase = false;
        };
        for (const auto& [name, count] : uses) {
            std::vector<u8> data;
            Storage::DataBase::Instance().Load(Storage::BlobType::PipelineKey, name, data);
            if (data.empty()) {
                continue;
            }
            visited.insert(name);
            sessions = std::max(sessions, count);
            visit(name, std::move(data));
        }
        if (!visited.empty()) {
            std::printf("Pipeline warm-up: %zu pipelines the game used before go first (used in up "
                        "to %u sessions)\n",
                        visited.size(), sessions);
        }
    }
    // gow3 (RAM5): the tiny warm-up ends here; the rest of the store is left for the game.
    if (Warmup::TinyWarmup()) {
        used_before_read = true;
    }
    Storage::DataBase::Instance().ForEachNamedBlob(
        Storage::BlobType::PipelineKey, [&](std::string_view name, std::vector<u8>&& data) {
            if (!visited.empty() && visited.contains(std::string(name))) {
                return;
            }
            visit(name, std::move(data));
        });

    if (pool) {
        stage = "Building pipelines";
        pool->Wait(report);
        warmup_pool = nullptr;
        // Every slot was reserved by the loaders; the ones whose build failed stay out.
        for (auto& [key, pipeline] : warmup_graphics) {
            graphics_pipelines[key] = std::move(pipeline);
        }
        for (auto& [key, pipeline] : warmup_compute) {
            compute_pipelines[key] = std::move(pipeline);
        }
        u32 empty_slots = 0;
        for (auto it = graphics_pipelines.begin(); it != graphics_pipelines.end();) {
            empty_slots += !it->second;
            it = it->second ? std::next(it) : graphics_pipelines.erase(it);
        }
        for (auto it = compute_pipelines.begin(); it != compute_pipelines.end();) {
            empty_slots += !it->second;
            it = it->second ? std::next(it) : compute_pipelines.erase(it);
        }
        // A slot stays empty when its build failed or was not kept (memory). More than that means
        // built pipelines went in under another key than their record's and the game will not find
        // them (the key's padding bytes once did this: vk_graphics_pipeline.h).
        if (const u32 explained = pool->failed.load() + g_warmup_filled.load();
            empty_slots > explained) {
            std::printf("Pipeline warm-up: %u preloaded pipelines are not reachable under their "
                        "record's key and will be compiled again in game (a bug, please report it)\n",
                        empty_slots - explained);
        }
        num_pipelines -= pool->failed;
        warmup_graphics.clear();
        warmup_compute.clear();
        pool.reset();
    }
    save_filled();
    // gow3: peak memory of the whole process (runtime and driver included), to judge whether
    // GOW3_PRECOMPILE fits on smaller PCs.
#ifdef _WIN32
    PROCESS_MEMORY_COUNTERS memory{.cb = sizeof(memory)};
    K32GetProcessMemoryInfo(GetCurrentProcess(), &memory, sizeof(memory));
#else
    // Linux: the peak resident size (VmHWM), as in locossaurorex's Linux fix of this line in
    // Lesca's port (GPL-2.0), here through the warm-up's own /proc reader.
    const struct {
        double PeakWorkingSetSize;
    } memory{double(Warmup::CurrentMemoryUse().peak_working_set_mib) * 1048576.0};
#endif
    // gow3: the small warm-up's records that were read but not built any more (it had stopped)
    // are not pipelines of this preload; each still counts in g_warmup_filled (an empty slot).
    const u32 small_left = g_warmup_gate.Left();
    num_pipelines -= std::min(num_pipelines, g_warmup_gate.LeftQueued());
    std::printf("Pipeline warm-up: %u of %u pipelines in %.2f s (%u threads), peak process memory "
                "%.0f MiB\n",
                num_pipelines, num_total_pipelines,
                std::chrono::duration<double>(std::chrono::steady_clock::now() - started).count(),
                warmup_threads, memory.PeakWorkingSetSize / 1048576.0);
    // gow3 (RAM5): of the small warm-up's pipelines, the ones built for the disk only (or found
    // there) and the ones kept ready.
    const u32 small_disk_now =
        g_warmup_filled.load() - std::min(g_warmup_filled.load(), g_warmup_gate.LeftQueued());
    const u32 small_kept = num_pipelines - std::min(num_pipelines, small_disk_now);
    const u32 small_on_disk = small_disk_now + on_disk_before;
    if (prepare) {
        // What is still not listed after it (the list as it is on disk now).
        const auto& folder = Storage::DataBase::Instance().Folder();
        std::unordered_set<std::string> listed_now;
        for (auto& name : Warmup::LoadFilled(folder, PipelineFallback::DriverTag())) {
            listed_now.insert(std::move(name));
        }
        const bool stopped = g_warmup_gate.WasStopped();
        const u32 unlisted_after = count_unlisted(listed_now);
        const u32 floor = Warmup::PrepareFloor(unlisted_after, g_warmup_gate.Filled(), stopped);
        Warmup::SavePrepare(folder, true, floor);
        std::printf("Pipeline warm-up: prepare pass: %u pipelines built for the disk or found there "
                    "(%u newly listed as on disk), %u were listed before, %u were left%s; %u of "
                    "the %u it was for are still not listed, and the next prepare pass starts "
                    "with %u more than %u\n",
                    small_disk_now, g_warmup_gate.Filled(), on_disk_before, small_left,
                    stopped ? " (it stopped: the free commit was under its line)" : "",
                    unlisted_after, unlisted_before, Warmup::PrepareMinRecords, floor);
    } else if (small_fill) {
        std::printf("Pipeline warm-up: small memory mode: %u pipelines are ready, %u more are on "
                    "disk (%u built or found there now, %u listed by an earlier start), %u were "
                    "left for a later start or for the game to build when it needs them (the "
                    "preload keeps down to %llu MiB of free commit and stops under %llu)\n",
                    small_kept, small_on_disk, small_disk_now, on_disk_before, small_left,
                    static_cast<unsigned long long>(Warmup::g_keep_line_mib.load()),
                    static_cast<unsigned long long>(Warmup::g_small_stop_mib.load()));
    } else if (Warmup::SmallWarmup()) {
        std::printf("Pipeline warm-up: %s memory mode: %u pipelines are ready, %u more are on "
                    "disk (listed by an earlier start: the game loads them from there when it "
                    "needs them), %u were left for the game to build when it needs them (the "
                    "preload stops under %llu MiB of free commit)\n",
                    Warmup::TinyWarmup() ? "low" : "small", num_pipelines, on_disk_before,
                    small_left, static_cast<unsigned long long>(Warmup::ReaderStopLineMiB()));
    } else if (g_warmup_filled) {
        std::printf("Pipeline warm-up: %u pipelines were built into the driver's cache only (memory "
                    "limits), %u kept ready\n",
                    g_warmup_filled.load(), num_pipelines - g_warmup_filled.load());
    }
    if (const u64 on_disk = PipelineBinaryCache::NotMadeOnDisk()) {
        std::printf("Pipeline warm-up: %llu of the pipelines that are not kept were not made: "
                    "their binaries are on disk already\n",
                    static_cast<unsigned long long>(on_disk));
    }
    Warmup::LogMemory("after the pipeline preload");
    if (prepare) {
        // The game that starts next writes the player's note.
    } else if (Warmup::SmallWarmup()) {
        Warmup::LogSmallMemory(small_kept, small_fill ? small_on_disk : on_disk_before,
                               small_left);
    } else if (g_warmup_filled) {
        Warmup::LogTightMemory(num_pipelines - g_warmup_filled.load(), num_pipelines,
                               g_warmup_filled.load());
    }
    LOG_INFO(Render, "Preloaded {} pipelines", num_pipelines);
    ReportPipelineBinaryCache();
    // Each session saves a motion pipeline again under a new permutation: older copies go.
    for (auto& [identity, names] : motion_records) {
        const auto written = [](const std::string& name) {
            std::error_code error;
            return std::filesystem::last_write_time(
                Storage::DataBase::Instance().Folder() / (name + ".key"), error);
        };
        const auto newest = std::ranges::max_element(names, {}, written);
        for (auto it = names.begin(); it != names.end(); ++it) {
            if (it != newest) {
                stale.push_back(*it);
            }
        }
    }
    if (!motion_records.empty()) {
        std::printf("Pipeline warm-up: kept %zu motion-vector records (built in game)\n",
                    motion_records.size());
    }
    if (other_soft_setting) {
        std::printf("Pipeline warm-up: kept %u records of the other soft shadow setting\n",
                    other_soft_setting);
    }
    if (MotionPreload::rebased || MotionPreload::refused) {
        std::printf("Pipeline warm-up: %u motion-vector shaders loaded at this session's buffer "
                    "addresses, %u left to build in game\n",
                    MotionPreload::rebased.load(), MotionPreload::refused.load());
    }
    if (!stale.empty()) {
        LOG_WARNING(Render, "{} stale pipelines were found. Consider re-generating the cache",
                    stale.size());
    }
    for (const auto& name : stale) {
        Storage::DataBase::Instance().Remove(Storage::BlobType::PipelineKey, name);
    }
    if (!stale.empty()) {
        std::printf("Pipeline warm-up: removed %zu records that cannot be preloaded (%u damaged)\n",
                    stale.size(), damaged);
    }

    Storage::DataBase::Instance().FinishPreload();
}

void PipelineCache::StartOnDemand() {
    PipelineBinaryCache::SetTightCommit(Warmup::SmallWarmup());
    CheckCacheProfile();
    Storage::DataBase::Instance().FinishPreload();
    std::printf("Pipeline startup: on demand, no bulk warm-up\n");
}

// gow3: one cached shader stage read by the background warm-up, shared by every cached
// pipeline that uses it. A pool thread fills it; the GPU thread merges it into program_cache
// once (MergeWarmStage).
struct PipelineCache::WarmStage {
    vk::Device device;
    std::unique_ptr<Program> program;
    Shader::StageSpecialization spec{};
    std::optional<Shader::Gcn::FetchShaderData> fetch;
    size_t perm_idx{};
    vk::ShaderModule module{};
    // GPU thread, from the merge on.
    bool merged = false;
    bool module_kept = false;           ///< the module now belongs to a Program
    const Shader::Info* info = nullptr; ///< null: not usable (read failed or conflict)
    vk::ShaderModule result{};

    ~WarmStage() {
        if (module && !module_kept) {
            device.destroyShaderModule(module);
        }
    }
};

// gow3: StartBackgroundWarmUp. The pool reads the store and builds the pipelines at low
// priority; the GPU thread merges the stages and publishes the pipelines a few at a time.
struct PipelineCache::BackgroundWarmup {
    struct Entry {
        std::chrono::steady_clock::time_point queued;
        bool compute = false;
        GraphicsPipelineKey graphics_key{};
        ComputePipelineKey compute_key{};
        GraphicsPipeline::SerializationSupport sdata{};
        std::array<std::shared_ptr<WarmStage>, MaxShaderStages> stages{};
    };
    struct Built {
        GraphicsPipelineKey graphics_key{};
        ComputePipelineKey compute_key{};
        std::unique_ptr<GraphicsPipeline> graphics;
        std::unique_ptr<ComputePipeline> compute;
    };

    std::unordered_map<u64, std::shared_ptr<WarmStage>> stages; ///< read job only
    WarmupInbox<Entry> read;
    WarmupInbox<Built> built;
    std::atomic<u32> total{0}, done{0};
    std::atomic<bool> reading{true}, stopping{false};
    std::atomic<u64> reader_ns{0}, entry_ns{0}, shader_io_ns{0}, module_ns{0};
    std::atomic<u64> read_queue_ns{0}, build_queue_ns{0}, build_ns{0};
    std::atomic<u32> entries{0}, modules{0}, submitted{0}, completed{0};
    u64 pump_ns = 0, pump_max_ns = 0, pump_gap_max_ns = 0;
    u32 batches = 0;
    bool finished = false;
    u32 loaded = 0, threads = 0;
    std::chrono::steady_clock::time_point started, last_batch;
    std::chrono::steady_clock::time_point last_pump{}, last_report{};
    std::unique_ptr<WarmupPool> pool; ///< last: its jobs use the members above
};

bool PipelineCache::StartBackgroundWarmUp() {
    if (!Storage::DataBase::Instance().ConcurrentReads()) {
        return false;
    }
    if (!CheckCacheProfile()) {
        return true; // nothing cached yet
    }
    background = new BackgroundWarmup;
    auto& warm = *background;
    warm.started = std::chrono::steady_clock::now();
    warm.threads = WarmupThreadCount(std::max(1u, std::thread::hardware_concurrency()));
    warm.pool = std::make_unique<WarmupPool>(warm.threads, true);
    // The first job reads the whole store; with one thread the builds queue behind it.
    warm.pool->Push([this, &warm] {
        const auto reader_started = std::chrono::steady_clock::now();
        auto& db = Storage::DataBase::Instance();
        warm.total = u32(db.CountBlobs(Storage::BlobType::PipelineKey));
        db.ForEachBlob(
            Storage::BlobType::PipelineKey,
            [&](std::vector<u8>&& data) {
                try {
                    ReadWarmEntry(warm, std::move(data));
                } catch (const std::exception&) {
                    // gow3: a damaged record is skipped, not the rest of the store.
                    warm.done.fetch_add(1, std::memory_order_relaxed);
                }
            },
            [&] { return warm.stopping.load(std::memory_order_relaxed); });
        warm.stages.clear();
        warm.reader_ns = ElapsedNs(reader_started);
        warm.reading = false;
        return true;
    });
    std::printf("Pipeline warm-up: loading in the background (%u threads)\n", warm.threads);
    return true;
}

void PipelineCache::ReadWarmEntry(BackgroundWarmup& warm, std::vector<u8>&& data) {
    const auto entry_started = std::chrono::steady_clock::now();
    SCOPE_EXIT { warm.entry_ns += ElapsedNs(entry_started); ++warm.entries; };
    const auto skip = [&] { warm.done.fetch_add(1, std::memory_order_relaxed); };
    Serialization::Archive ar{std::move(data)};
    Serialization::Reader pldata{ar};
    u32 version{};
    pldata.Read(version);
    if (version != CurrentPipelineKeyVersion()) {
        return skip();
    }
    u32 is_compute{};
    pldata.Read(is_compute);

    BackgroundWarmup::Entry entry{};
    entry.compute = is_compute != 0;
    std::array<u64, MaxShaderStages> hashes{};
    if (entry.compute) {
        entry.compute_key.Deserialize(ar);
        ComputePipeline::SerializationSupport sdata{};
        sdata.Deserialize(ar);
        hashes[0] = entry.compute_key.value;
    } else {
        entry.graphics_key.Deserialize(ar);
        entry.sdata.Deserialize(ar);
        for (u32 i = 0; i < MaxShaderStages; ++i) {
            hashes[i] = entry.graphics_key.stage_hashes[i];
        }
    }

    auto& db = Storage::DataBase::Instance();
    for (u32 i = 0; i < MaxShaderStages; ++i) {
        if (!hashes[i]) {
            continue;
        }
        auto& stage = warm.stages[hashes[i]];
        if (!stage) {
            stage = std::make_shared<WarmStage>();
            stage->device = instance.GetDevice();
            stage->program = std::make_unique<Program>();
            stage->spec.info = &stage->program->info;
            const auto io_started = std::chrono::steady_clock::now();
            u64 module_time = 0;
            std::vector<u8> meta_blob;
            db.Load(Storage::BlobType::ShaderMeta, fmt::format("{:#018x}", hashes[i]), meta_blob);
            if (!meta_blob.empty()) {
                Serialization::Archive meta_ar{std::move(meta_blob)};
                if (LoadShaderMeta(meta_ar, stage->program->info, stage->fetch, stage->spec,
                                   stage->perm_idx)) {
                    std::vector<u32> spv;
                    db.Load(Storage::BlobType::ShaderBinary,
                            ShaderBinaryName(stage->program->info.pgm_hash, stage->perm_idx), spv);
                    if (!spv.empty()) {
                        const auto module_started = std::chrono::steady_clock::now();
                        stage->module = CompileSPV(spv, stage->device);
                        module_time = ElapsedNs(module_started);
                        warm.module_ns += module_time;
                        ++warm.modules;
                    }
                }
            }
            warm.shader_io_ns += ElapsedNs(io_started) - module_time;
            if (!stage->module) {
                stage->merged = true; // unusable: info stays null
            }
        }
        entry.stages[i] = stage;
    }
    entry.queued = std::chrono::steady_clock::now();
    warm.read.Push(std::move(entry));
}

bool PipelineCache::MergeWarmStage(WarmStage& stage) {
    stage.merged = true;
    const u64 hash = stage.program->info.pgm_hash;
    const auto it_pgm = program_cache.find(hash);
    if (it_pgm == program_cache.end()) {
        Program* program = stage.program.get();
        program->InsertPermut(stage.module, std::move(stage.spec), stage.perm_idx);
        program_cache.emplace(hash, std::move(stage.program));
        stage.module_kept = true;
        stage.result = stage.module;
        stage.info = &program->info;
        return true;
    }
    // The game already uses this shader: its permutations are the ones that count.
    Program& program = *it_pgm->second;
    if (program.PendingInitial()) {
        return false; // its Info is not translated yet
    }
    // A permutation the game compiles takes an index past every cached one
    // (NewPermutationIndex), so a cached permutation keeps its own even while one is pending.
    const auto it = std::ranges::find(program.modules, stage.spec, &Program::Module::spec);
    if (it != program.modules.end()) {
        if (size_t(std::distance(program.modules.begin(), it)) != stage.perm_idx) {
            return false;
        }
        stage.result = it->module;
    } else {
        if (stage.perm_idx < program.modules.size() && program.modules[stage.perm_idx].module) {
            return false;
        }
        stage.spec.info = &program.info;
        program.InsertPermut(stage.module, std::move(stage.spec), stage.perm_idx);
        stage.module_kept = true;
        stage.result = stage.module;
    }
    stage.info = &program.info;
    return true;
}

void PipelineCache::PumpWarmUp() {
    if (!background || background->finished) {
        return;
    }
    auto& warm = *background;
    using namespace std::chrono_literals;
    const auto pump_started = std::chrono::steady_clock::now();
    if (warm.last_pump.time_since_epoch().count()) {
        warm.pump_gap_max_ns = std::max(warm.pump_gap_max_ns,
            u64(std::chrono::duration_cast<std::chrono::nanoseconds>(
                    pump_started - warm.last_pump).count()));
    }
    warm.last_pump = pump_started;
    SCOPE_EXIT {
        const auto ns = ElapsedNs(pump_started);
        warm.pump_ns += ns;
        warm.pump_max_ns = std::max(warm.pump_max_ns, ns);
    };

    // Built pipelines: the first one ready for a key wins (the game may have compiled it).
    for (auto& built : warm.built.Take(64)) {
        const bool kept =
            built.graphics
                ? PublishFirst(graphics_pipelines, built.graphics_key, std::move(built.graphics))
                : PublishFirst(compute_pipelines, built.compute_key, std::move(built.compute));
        warm.loaded += kept;
        warm.done.fetch_add(1, std::memory_order_relaxed);
    }

    const auto now = std::chrono::steady_clock::now();
    if (now - warm.last_batch < 4ms) {
        return;
    }
    warm.last_batch = now;
    ++warm.batches;
    const u32 done = warm.done + warm.pool->failed;
    Gow3Overlay::SetBackgroundLoading(done, std::max(warm.total.load(), done));

    static const std::array<Shader::RuntimeInfo, MaxShaderStages> no_runtime_infos{};
    for (auto& entry : warm.read.Take(32)) {
        warm.read_queue_ns += ElapsedNs(entry.queued);
        if (entry.compute ? compute_pipelines.contains(entry.compute_key)
                          : graphics_pipelines.contains(entry.graphics_key)) {
            warm.done.fetch_add(1, std::memory_order_relaxed); // the game compiled it first
            continue;
        }
        std::array<const Shader::Info*, MaxShaderStages> infos{};
        std::array<vk::ShaderModule, MaxShaderStages> modules{};
        std::optional<Shader::Gcn::FetchShaderData> fetch;
        bool usable = true;
        {
            std::unique_lock lock{programs_mutex};
            for (u32 i = 0; i < MaxShaderStages && usable; ++i) {
                if (!entry.stages[i]) {
                    continue;
                }
                auto& stage = *entry.stages[i];
                if (!stage.merged) {
                    MergeWarmStage(stage);
                }
                usable = stage.info != nullptr;
                infos[i] = stage.info;
                modules[i] = stage.result;
                fetch = stage.fetch; // the blocking load keeps the last stage's too
            }
        }
        if (!usable) {
            warm.done.fetch_add(1, std::memory_order_relaxed);
            continue;
        }
        ++warm.submitted;
        warm.pool->Push([this, &warm, queued = std::chrono::steady_clock::now(),
                          compute = entry.compute, graphics_key = entry.graphics_key,
                         compute_key = entry.compute_key, sdata = entry.sdata, infos, modules,
                         fetch]() mutable {
            const auto build_started = std::chrono::steady_clock::now();
            warm.build_queue_ns += ElapsedNs(queued);
            SCOPE_EXIT { warm.build_ns += ElapsedNs(build_started); ++warm.completed; };
            BackgroundWarmup::Built built{graphics_key, compute_key};
            if (compute) {
                ComputePipeline::SerializationSupport compute_data{};
                built.compute = std::make_unique<ComputePipeline>(
                    instance, scheduler, desc_heap, profile, *pipeline_cache, compute_key,
                    *infos[0], modules[0], compute_data, true);
            } else {
                const PipelineBinaryCache::ScopedPurpose purpose{
                    PipelineBinaryCache::Purpose::Keep};
                built.graphics = std::make_unique<GraphicsPipeline>(
                    instance, scheduler, desc_heap, profile, graphics_key, *pipeline_cache, infos,
                    no_runtime_infos, fetch, modules, sdata, true);
            }
            warm.built.Push(std::move(built));
            return true;
        });
    }

    if (now - warm.last_report >= 1s) {
        warm.last_report = now;
        std::printf("Warm-up progress: %.2f s, read %u, submitted %u, completed %u, done %u/%u, "
                    "batches %u, reading %u\n",
                    std::chrono::duration<double>(now - warm.started).count(),
                    warm.entries.load(), warm.submitted.load(), warm.completed.load(),
                    warm.done.load(), warm.total.load(), warm.batches, unsigned(warm.reading.load()));
    }

    if (warm.reading || !warm.read.Empty() || !warm.pool->Idle() || !warm.built.Empty()) {
        return;
    }
    std::printf("Pipeline warm-up: %u of %u pipelines in %.2f s in the background (%u threads)\n",
                warm.loaded, warm.total.load(),
                std::chrono::duration<double>(now - warm.started).count(), warm.threads);
    LOG_INFO(Render, "Preloaded {} pipelines in the background", warm.loaded);
    ReportPipelineBinaryCache();
    std::printf("Warm-up profile: reader wall %.3f s, entries %.3f s, shader IO/meta %.3f s, "
                "modules %.3f s (%u); GPU pump %.3f s, max %.3f ms, gap max %.3f ms, "
                "batches %u; builds %.3f thread-s, read queue %.3f item-s, "
                "build queue %.3f item-s\n",
                warm.reader_ns.load() / 1e9, warm.entry_ns.load() / 1e9,
                warm.shader_io_ns.load() / 1e9, warm.module_ns.load() / 1e9, warm.modules.load(),
                warm.pump_ns / 1e9, warm.pump_max_ns / 1e6, warm.pump_gap_max_ns / 1e6,
                warm.batches, warm.build_ns.load() / 1e9, warm.read_queue_ns.load() / 1e9,
                warm.build_queue_ns.load() / 1e9);
    std::printf("Pipeline binary profile: keys %.3f thread-s, disk/decode/migration %.3f thread-s, "
                "binary handles %.3f thread-s, driver restore %.3f thread-s, "
                "driver compile %.3f thread-s\n",
                binary_key_ns.load() / 1e9, binary_load_ns.load() / 1e9,
                binary_handles_ns.load() / 1e9, binary_restore_ns.load() / 1e9,
                binary_compile_ns.load() / 1e9);
    extern std::atomic<u64> g_gow3_pipeline_total_ns, g_gow3_pipeline_driver_ns;
    extern std::atomic<u32> g_gow3_pipelines_built;
    const u32 built = std::max(1u, g_gow3_pipelines_built.load());
    std::printf("Pipeline build time: %u graphics pipelines, %.1f ms each (driver %.1f ms, the rest "
                "%.1f ms), %.1f s in all\n",
                built, g_gow3_pipeline_total_ns / 1e6 / built, g_gow3_pipeline_driver_ns / 1e6 / built,
                (g_gow3_pipeline_total_ns - g_gow3_pipeline_driver_ns) / 1e6 / built,
                g_gow3_pipeline_total_ns / 1e9);
    // The idle threads stay parked (StopWarmUp).
    warm.finished = true;
    Gow3Overlay::SetBackgroundLoading(0, 0);
    Storage::DataBase::Instance().FinishPreload();
}

void PipelineCache::StopWarmUp() {
    if (!background) {
        return;
    }
    background->stopping = true;
    background->pool->Drain();
    // ponytail: leaked with its parked threads (this runs at exit only): a thread that ended
    // while the game ran crashed in ntdll (RtlWakeAllConditionVariable). Join them once the
    // cause is known.
    background = nullptr;
    Gow3Overlay::SetBackgroundLoading(0, 0);
}

void PipelineCache::Sync() {
    StopWarmUp();
    FinishCompilations();
    Storage::DataBase::Instance().Close();
}

} // namespace Vulkan

namespace Shader {

void Info::Serialize(Serialization::Archive& ar) const {
    Serialization::Writer info{ar};

    info.Write(this, sizeof(InfoPersistent));
    info.Write(flattened_ud_buf);
    srt_info.Serialize(ar);
}

bool Info::Deserialize(Serialization::Archive& ar) {
    Serialization::Reader info{ar};

    info.Read(this, sizeof(Shader::InfoPersistent));
    info.Read(flattened_ud_buf);

    return srt_info.Deserialize(ar);
}

void Gcn::FetchShaderData::Serialize(Serialization::Archive& ar) const {
    Serialization::Writer fetch{ar};
    ar.Grow(6 + attributes.size() * sizeof(VertexAttribute));

    fetch.Write(size);
    fetch.Write(vertex_offset_sgpr);
    fetch.Write(instance_offset_sgpr);
    fetch.Write(attributes);
}

bool Gcn::FetchShaderData::Deserialize(Serialization::Archive& ar) {
    Serialization::Reader fetch{ar};

    fetch.Read(size);
    fetch.Read(vertex_offset_sgpr);
    fetch.Read(instance_offset_sgpr);
    fetch.Read(attributes);

    return true;
}

void PersistentSrtInfo::Serialize(Serialization::Archive& ar) const {
    Serialization::Writer srt{ar};

    srt.Write(this, sizeof(*this));
    if (walker_func_size) {
        srt.Write(reinterpret_cast<void*>(walker_func), walker_func_size);
    }
}

bool PersistentSrtInfo::Deserialize(Serialization::Archive& ar) {
    Serialization::Reader srt{ar};

    srt.Read(this, sizeof(*this));

    if (walker_func_size) {
        walker_func = RegisterWalkerCode(ar.CurrPtr(), walker_func_size);
        ar.Advance(walker_func_size);
    }

    return true;
}

void StageSpecialization::Serialize(Serialization::Archive& ar) const {
    Serialization::Writer spec{ar};

    spec.Write(start);
    spec.Write(runtime_info);

    spec.Write(bitset.to_string());

    if (fetch_shader_data) {
        spec.Write(sizeof(*fetch_shader_data));
        fetch_shader_data->Serialize(ar);
    } else {
        spec.Write(size_t{0});
    }

    spec.Write(vs_attribs);
    spec.Write(buffers);
    spec.Write(images);
    spec.Write(fmasks);
    spec.Write(samplers);
}

bool StageSpecialization::Deserialize(Serialization::Archive& ar) {
    Serialization::Reader spec{ar};

    spec.Read(start);
    spec.Read(runtime_info);

    std::string bits{};
    spec.Read(bits);
    bitset = std::bitset<MaxStageResources>(bits);

    u64 fetch_data_size{};
    spec.Read(fetch_data_size);

    if (fetch_data_size) {
        Gcn::FetchShaderData fetch_data;
        fetch_data.Deserialize(ar);
        fetch_shader_data = fetch_data;
    }

    spec.Read(vs_attribs);
    spec.Read(buffers);
    spec.Read(images);
    spec.Read(fmasks);
    spec.Read(samplers);

    return true;
}

} // namespace Shader
