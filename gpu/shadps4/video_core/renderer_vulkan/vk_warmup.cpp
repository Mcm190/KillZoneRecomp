// SPDX-FileCopyrightText: Copyright 2026 OWL fork
// SPDX-License-Identifier: GPL-2.0-or-later
// gow3: first-run shader warm-up, after Mevlock's uncharted_pc-dev
// (https://github.com/Mevlock/uncharted_pc-dev, GPL-2.0-or-later). The port ships a list of the
// shader variants and pipeline keys of a long play (no game code); the shaders are rebuilt from
// the player's own game files and stored in the pipeline cache, which the normal warm-up then
// loads. Off unless asked for:
//   GOW3_WARMUP_VERIFY=1     rebuild every variant the cache holds and compare the SPIR-V
//   GOW3_WARMUP_VERIFY=list  the same for the shipped list, against its recorded hashes
//   GOW3_WARMUP_SEED         fill an empty cache from the shipped list (default on; 0 = off)
//   GOW3_WARMUP_DIR          folder of the shipped files (default: warmup)

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <mutex>
#include <set>
#include <thread>
#include <unordered_map>
#include <unordered_set>
#include <xxhash.h>

#include <fmt/format.h>

#include "common/hash.h"
#include "common/serdes.h"
#include "core/emulator_settings.h"
#include "shader_recompiler/frontend/fetch_shader.h"
#include "shader_recompiler/info.h"
#include "video_core/cache_storage.h"
#include "video_core/renderer_vulkan/gow3_motion_preload.h"
#include "video_core/renderer_vulkan/vk_instance.h"
#include "video_core/renderer_vulkan/vk_pipeline_cache.h"
#include "shader_recompiler/ir/passes/light_tile_bounds.h"
#include "shader_recompiler/recompiler_toggles.h"
#include "video_core/renderer_vulkan/vk_pipeline_serialization.h"
#include "video_core/renderer_vulkan/vk_warmup_build.h"
#include "video_core/renderer_vulkan/vk_warmup_files.h"
#include "video_core/renderer_vulkan/vk_warmup_memory.h"

extern "C" int runtime_file_translate(const char* guest, char* out, size_t size);

namespace Vulkan {
namespace {

using Clock = std::chrono::steady_clock;
using Progress = std::function<void(u32 done, u32 total, const char* stage)>;
/// (program hash, its copy shader)
using CodeKey = std::pair<u64, bool>;

double Seconds(Clock::time_point since) {
    return std::chrono::duration<double>(Clock::now() - since).count();
}

/// GOW3_WARMUP_VERIFY or GOW3_WARMUP_SEED; null when unset, empty or "0".
const char* Env(const char* name) {
    const char* value = std::getenv(name);
    return value && *value && std::strcmp(value, "0") ? value : nullptr;
}

/// Host path of a file of the game folder; empty when there is none.
std::filesystem::path GameFile(const std::string& relative) {
    char host[1024];
    const std::string guest = "/app0/" + relative;
    if (runtime_file_translate(guest.c_str(), host, sizeof(host)) != 0) {
        return {};
    }
    std::error_code error;
    std::filesystem::path path{host};
    return std::filesystem::exists(path, error) ? path : std::filesystem::path{};
}

struct Shipped {
    Warmup::List list;
    Warmup::ShaderIndex index;
    u64 list_hash{};
};

bool LoadShipped(Shipped& out) {
    const char* env = std::getenv("GOW3_WARMUP_DIR");
    const std::filesystem::path dir = env && *env ? env : "warmup";
    std::vector<u8> packed, plain, locations;
    std::string error;
    if (!Warmup::ReadWholeFile(dir / "variants.list.gz", packed) ||
        !Warmup::Gunzip(packed, plain) ||
        !Warmup::ReadWholeFile(dir / "ship-locations.tsv", locations)) {
        std::printf("Shader warm-up: cannot read variants.list.gz and ship-locations.tsv\n");
        return false;
    }
    const auto text = [](const std::vector<u8>& bytes) {
        return std::string_view{reinterpret_cast<const char*>(bytes.data()), bytes.size()};
    };
    if (!Warmup::ParseList(text(plain), out.list, error)) {
        std::printf("Shader warm-up: variants.list: %s\n", error.c_str());
        return false;
    }
    if (!out.index.Parse(text(locations), error)) {
        std::printf("Shader warm-up: ship-locations.tsv: %s\n", error.c_str());
        return false;
    }
    out.list_hash = XXH3_64bits(packed.data(), packed.size());
    return true;
}

/// GOW3_WARMUP_WHOLE_FILES=1: the seed loads each game file whole, as before 1.4 (A/B; up to 1.5 GiB
/// a thread). By default only the blocks that hold a shader are read (Warmup::ExtractShaders).
bool WholeFiles() {
    const char* value = std::getenv("GOW3_WARMUP_WHOLE_FILES");
    return value && *value && std::strcmp(value, "0");
}

/// Reads the wanted shaders out of the game files (each file once, on two threads).
/// `progress`: called on the calling thread, with the game files read so far.
std::map<CodeKey, std::vector<u32>> LoadCode(const Warmup::ShaderIndex& index,
                                             const std::set<CodeKey>& wanted, u32& files_read,
                                             const Progress& progress = {}) {
    struct Item {
        CodeKey key;
        Warmup::Location location;
    };
    std::map<u32, std::vector<Item>> by_file;
    for (const CodeKey& key : wanted) {
        const Warmup::Location* location =
            key.second ? index.Find(key.first, Warmup::CopyShaderType) : index.FindMain(key.first);
        if (location) {
            by_file[location->file].push_back({key, *location});
        }
    }
    const std::vector<std::pair<u32, std::vector<Item>>> files{by_file.begin(), by_file.end()};
    std::map<CodeKey, std::vector<u32>> code;
    std::mutex mutex;
    std::atomic<size_t> next{0};
    std::atomic<u64> file_bytes{0}, blocks{0};
    std::atomic<u32> chained{0};
    const bool whole = WholeFiles();
    const auto caller = std::this_thread::get_id();
    const auto read = [&] {
        for (size_t i; (i = next++) < files.size();) {
            // (The loading screen: a seed reads about 290 files, half a minute on a slow disk.)
            if (progress && std::this_thread::get_id() == caller) {
                progress(u32(i), u32(files.size()), "Reading the game files");
            }
            const std::string& name = index.Files()[files[i].first];
            std::vector<u8> data;
            const auto patch = GameFile(name + ".patch");
            if (!whole) {
                std::vector<Warmup::WantedShader> shaders;
                shaders.reserve(files[i].second.size());
                for (const Item& item : files[i].second) {
                    shaders.push_back({item.location, item.key.first});
                }
                Warmup::ExtractStats stats;
                if (!Warmup::ExtractShaders(GameFile(name), patch, shaders, &stats)) {
                    std::printf("Shader warm-up: cannot read %s\n", name.c_str());
                    continue;
                }
                file_bytes += stats.file_bytes;
                blocks += stats.blocks;
                chained += stats.chained;
                std::scoped_lock lock{mutex};
                for (size_t k = 0; k < shaders.size(); ++k) {
                    if (shaders[k].found) {
                        code.emplace(files[i].second[k].key, std::move(shaders[k].code));
                    }
                }
                continue;
            }
            if (!Warmup::LoadGameFile(GameFile(name), patch, data)) {
                std::printf("Shader warm-up: cannot read %s\n", name.c_str());
                continue;
            }
            for (const Item& item : files[i].second) {
                std::vector<u32> words;
                if (Warmup::ExtractShader(data, item.location, item.key.first, words)) {
                    std::scoped_lock lock{mutex};
                    code.emplace(item.key, std::move(words));
                }
            }
        }
    };
    {
        // One thread reads when RAM is short: with GOW3_WARMUP_WHOLE_FILES each holds a whole
        // decompressed game file.
        std::optional<std::jthread> second;
        if (!whole || Warmup::ThreadsForMemory(2) > 1) {
            second.emplace(read);
        }
        read();
    }
    files_read = u32(files.size());
    if (!whole) {
        std::printf("Shader warm-up: read %llu MiB of the game files (%llu blocks; %u files had to "
                    "be unpacked from their start)\n",
                    static_cast<unsigned long long>(file_bytes.load() >> 20),
                    static_cast<unsigned long long>(blocks.load()), chained.load());
    }
    return code;
}

/// The variants the cache on disk holds, with the XXH3 of their SPIR-V.
std::vector<Warmup::Variant> HeldVariants() {
    auto& db = Storage::DataBase::Instance();
    std::vector<Warmup::Variant> out;
    db.ForEachNamedBlob(
        Storage::BlobType::ShaderMeta, [&](std::string_view, std::vector<u8>&& data) {
            try {
                Serialization::Archive ar{std::move(data)};
                Shader::Info info;
                std::optional<Shader::Gcn::FetchShaderData> fetch;
                Shader::StageSpecialization spec{};
                size_t perm_idx{};
                if (!LoadShaderMeta(ar, info, fetch, spec, perm_idx)) {
                    return; // an older format, or a motion vertex shader
                }
                std::vector<u32> spv;
                db.Load(Storage::BlobType::ShaderBinary,
                        ShaderBinaryName(info.pgm_hash, perm_idx), spv);
                if (spv.empty()) {
                    return;
                }
                // A soft shadow binary (the setting on) records no hash: the list's recipe is the
                // same for both variants, its SPIR-V is not (nothing to compare with when off).
                out.push_back({.pgm_hash = info.pgm_hash,
                               .hw_stage = u32(info.hw_stage),
                               .sw_stage = u32(info.sw_stage),
                               .perm = u32(perm_idx),
                               .spv_hash = SoftShadowVariant(info.pgm_hash) ||
                                                   Shader::Optimization::LightTile::IsClassifyShader(
                                                       info.pgm_hash)
                                               ? 0
                                               : XXH3_64bits(spv.data(), spv.size() * sizeof(u32)),
                               .spec = Warmup::SpecBytes(spec)});
            } catch (const std::exception&) {
                // damaged: the normal warm-up reports and removes it
            }
        });
    return out;
}

/// What the cache holds: the specialization of every variant by permutation hash (the name of its
/// meta), and which (program, specialization) pairs it has under any permutation number.
struct CacheHoldings {
    std::unordered_map<u64, std::vector<u8>> specs;
    /// Program and specialization -> the (lowest) number the cache holds that variant under.
    std::unordered_map<u64, u32> held;
    /// Program -> one above the highest number a variant of it has here (by its meta).
    std::unordered_map<u64, u32> next;
    static u64 Pair(u64 pgm_hash, const std::vector<u8>& spec) {
        return HashCombine(pgm_hash, XXH3_64bits(spec.data(), spec.size()));
    }
};

CacheHoldings CachedSpecs(const Progress& progress = {}) {
    auto& db = Storage::DataBase::Instance();
    CacheHoldings out;
    const u32 total = progress ? u32(db.CountBlobs(Storage::BlobType::ShaderMeta)) : 0;
    u32 visited = 0;
    db.ForEachNamedBlob(
        Storage::BlobType::ShaderMeta, [&](std::string_view, std::vector<u8>&& data) {
            if (progress) {
                progress(std::min(++visited, total), total, "Reading the shader cache");
            }
            try {
                Serialization::Archive ar{std::move(data)};
                Shader::Info info;
                std::optional<Shader::Gcn::FetchShaderData> fetch;
                Shader::StageSpecialization spec{};
                size_t perm_idx{};
                // Motion-vector vertex shaders too: only the specialization is read here, the
                // binary (with another session's buffer addresses) is not touched.
                struct Accept {
                    Accept() { MotionPreload::accept = true; }
                    ~Accept() { MotionPreload::accept = false; }
                };
                bool read = false;
                {
                    const Accept accept;
                    read = LoadShaderMeta(ar, info, fetch, spec, perm_idx);
                }
                if (!read) {
                    return;
                }
                // Exactly the list's bytes: a spare byte at the end (SpecBytes) made every
                // shader with fetch-shader attributes look like another variant than the list's.
                auto bytes = Warmup::SpecBytes(spec);
                const auto [place, first] =
                    out.held.try_emplace(CacheHoldings::Pair(info.pgm_hash, bytes), u32(perm_idx));
                if (!first) {
                    place->second = std::min(place->second, u32(perm_idx));
                }
                out.specs[HashCombine(info.pgm_hash, u64(perm_idx))] = std::move(bytes);
                auto& next = out.next[info.pgm_hash];
                next = std::max(next, u32(perm_idx) + 1);
            } catch (const std::exception&) {
            }
        });
    return out;
}

/// A shader that ends the process (an ASSERT in the recompiler) is left out from then on: its
/// name is in a file while it is built.
class CrashGuard {
public:
    explicit CrashGuard(const std::filesystem::path& folder)
        : lock_path{folder / "warmup.lock"}, skip_path{folder / "warmup.skip"} {
        std::vector<u8> bytes;
        if (Warmup::ReadWholeFile(lock_path, bytes) && !bytes.empty() && bytes[0] != ' ') {
            std::string name{bytes.begin(), std::ranges::find(bytes, u8('\n'))};
            name.erase(name.find_last_not_of(' ') + 1);
            if (std::FILE* file = std::fopen(skip_path.string().c_str(), "ab")) {
                std::fprintf(file, "%s\n", name.c_str());
                std::fclose(file);
            }
            std::printf("Shader warm-up: the last run ended while building %s, left out\n",
                        name.c_str());
        }
        if (Warmup::ReadWholeFile(skip_path, bytes)) {
            std::string name;
            for (const u8 c : bytes) {
                if (c != '\n') {
                    name += char(c);
                } else if (!name.empty()) {
                    skipped.insert(std::exchange(name, {}));
                }
            }
        }
        lock = std::fopen(lock_path.string().c_str(), "wb");
    }
    ~CrashGuard() {
        if (lock) {
            std::fclose(lock);
            std::error_code error;
            std::filesystem::remove(lock_path, error);
        }
    }
    CrashGuard(const CrashGuard&) = delete;

    bool Skips(const std::string& name) const {
        return skipped.contains(name);
    }
    /// Fixed width, rewritten in place: opening a file per shader is slow with a virus scanner.
    void Begin(const std::string& name) {
        Write(name);
    }
    void End() {
        Write("");
    }

private:
    void Write(const std::string& name) {
        if (lock) {
            std::fseek(lock, 0, SEEK_SET);
            std::fprintf(lock, "%-40s\n", name.c_str());
            std::fflush(lock);
        }
    }

    std::filesystem::path lock_path, skip_path;
    std::FILE* lock{};
    std::set<std::string> skipped;
};

struct Counts {
    u32 identical{}, guessed{}, spec{}, differs{}, unchecked{}, faulted{}, no_code{}, motion{},
        tessellation{}, crashed{};
    u32 motion_built{}; // of the unchecked ones: motion vertex shaders built for this session
};

struct Rebuilt {
    const Warmup::Variant& variant;
    Warmup::BuildOutput output;
};

/// Rebuilds the variants one after another. `check`: the recorded SPIR-V hashes belong to this
/// build and GPU. `motion_too`: motion vertex shaders are built as well when this session has
/// their buffers. `keep` receives each variant whose rebuild is good.
void BuildAll(const std::vector<Warmup::Variant>& variants,
              const std::map<CodeKey, std::vector<u32>>& code, const Shader::Profile& profile,
              bool check, bool motion_too, CrashGuard& guard, Counts& counts,
              const Progress& progress,
              const std::filesystem::path& mismatch_folder,
              const std::function<void(Rebuilt&)>& keep) {
    auto pools = std::make_unique<Shader::Pools>();
    auto last = Clock::now();
    u32 done = 0, reported = 0;
    for (const Warmup::Variant& v : variants) {
        ++done;
        if (progress && Seconds(last) > 0.2) {
            last = Clock::now();
            progress(done, u32(variants.size()), "Building shaders");
        }
        const std::string name = fmt::format("{:016x}_{}", v.pgm_hash, v.perm);
        const auto say = [&](const char* what) {
            if (++reported <= 40) {
                std::printf("Shader warm-up: %s (stage %u) %s\n", name.c_str(), v.hw_stage, what);
                std::fflush(stdout);
            }
        };
        if (guard.Skips(name)) {
            ++counts.crashed;
            continue;
        }
        Shader::StageSpecialization recorded{};
        if (!Warmup::ReadSpec(v.spec, recorded)) {
            ++counts.spec;
            say("has an unreadable specialization");
            continue;
        }
        const auto hw_stage = Shader::HwStage(v.hw_stage);
        // Motion vertex shaders embed buffer addresses of the running process. With the
        // object-motion buffers there (an upscaler or frame generation is on) the variant is
        // built for this session's addresses, as a compile in the game builds it; a later
        // session moves the addresses (gow3_motion_preload.h). Without the buffers there is
        // nothing to build it for. Left out in every case before: on a new cache the first
        // level start with an upscaler compiled its 176 motion pipelines in the first frame
        // (5.3 to 5.5 s on an RTX 4090, level-start block b18). GOW3_MOTION_PRELOAD=0 restores
        // that.
        const bool motion =
            hw_stage == Shader::HwStage::Vertex && recorded.runtime_info.hw.vs.motion_vectors;
        if (motion && !(motion_too && MotionPreload::Enabled())) {
            ++counts.motion;
            continue;
        }
        const auto found = code.find({v.pgm_hash, false});
        std::span<const u32> copy_code;
        if (hw_stage == Shader::HwStage::Geometry) {
            const auto copy = code.find({recorded.runtime_info.hw.gs.vs_copy_hash, true});
            if (copy != code.end()) {
                copy_code = copy->second;
            }
        }
        if (found == code.end() ||
            (hw_stage == Shader::HwStage::Geometry && copy_code.empty())) {
            ++counts.no_code;
            continue;
        }

        const Warmup::BuildInput input{.pgm_hash = v.pgm_hash,
                                       .hw_stage = hw_stage,
                                       .sw_stage = Shader::SwStage(v.sw_stage),
                                       .spec = v.spec};
        // A recipe from a player's list has no SPIR-V hash recorded (0): nothing to compare with.
        // "Softer shadow edges" changes the SPIR-V of two shaders on purpose: no hash to compare.
        // A motion variant's recorded hash belongs to the recorder's buffer addresses.
        const bool compare =
            check && v.spv_hash != 0 && !SoftShadowVariant(v.pgm_hash) &&
            !Shader::Optimization::LightTile::IsClassifyShader(v.pgm_hash) && !motion;
        guard.Begin(name);
        Rebuilt rebuilt{v, {}};
        Warmup::BuildStatus status{};
        size_t guess = 0;
        bool same = false;
        for (; guess < Warmup::Guesses.size(); ++guess) {
            status = Warmup::Build(input, found->second, copy_code, profile, *pools,
                                   Warmup::Guesses[guess], rebuilt.output);
            if (status != Warmup::BuildStatus::Built) {
                break;
            }
            const auto& spv = rebuilt.output.spv;
            same = XXH3_64bits(spv.data(), spv.size() * sizeof(u32)) == v.spv_hash;
            if (same || !compare) {
                break;
            }
        }
        guard.End();

        switch (status) {
        case Warmup::BuildStatus::Faulted:
            pools = std::make_unique<Shader::Pools>();
            ++counts.faulted;
            say("faulted");
            continue;
        case Warmup::BuildStatus::Skipped:
            ++counts.tessellation;
            continue;
        case Warmup::BuildStatus::SpecMismatch:
            ++counts.spec;
            say("spec mismatch");
            continue;
        case Warmup::BuildStatus::Built:
            break;
        }
        if (!compare) {
            ++counts.unchecked;
            counts.motion_built += motion;
        } else if (!same) {
            ++counts.differs;
            say("SPIR-V differs");
            if (!mismatch_folder.empty() && counts.differs <= 20) {
                std::error_code error;
                std::filesystem::create_directories(mismatch_folder, error);
                const auto path = mismatch_folder / (name + ".spv");
                if (std::FILE* file = std::fopen(path.string().c_str(), "wb")) {
                    std::fwrite(rebuilt.output.spv.data(), sizeof(u32), rebuilt.output.spv.size(),
                                file);
                    std::fclose(file);
                }
            }
            continue;
        } else if (guess) {
            ++counts.guessed;
        } else {
            ++counts.identical;
        }
        keep(rebuilt);
    }
    if (reported > 40) {
        std::printf("Shader warm-up: %u more not shown\n", reported - 40);
    }
}

std::string Describe(const Counts& c) {
    return fmt::format("identical {}, identical with another descriptor guess {}, spec mismatch "
                       "{}, SPIR-V differs {}, not checked (no recorded hash, other GPU or build) {}, faulted {}, no "
                       "game code {}, motion {}, tessellation {}, crashed before {}",
                       c.identical, c.guessed, c.spec, c.differs, c.unchecked, c.faulted,
                       c.no_code, c.motion, c.tessellation, c.crashed);
}

std::set<CodeKey> WantedCode(const std::vector<Warmup::Variant>& variants) {
    std::set<CodeKey> wanted;
    for (const Warmup::Variant& v : variants) {
        wanted.emplace(v.pgm_hash, false);
        if (Shader::HwStage(v.hw_stage) == Shader::HwStage::Geometry) {
            Shader::StageSpecialization spec{};
            if (Warmup::ReadSpec(v.spec, spec)) {
                wanted.emplace(spec.runtime_info.hw.gs.vs_copy_hash, true);
            }
        }
    }
    return wanted;
}

/// Whether the recorded SPIR-V hashes of the list apply to this build and GPU.
bool SameBuildAndGpu(const Warmup::List& list, const Shader::Profile& profile) {
    if (list.binary_version != ShaderBinaryVersionInUse() ||
        list.profile.size() != sizeof(Shader::Profile)) {
        return false;
    }
    Shader::Profile recorded{};
    std::memcpy(&recorded, list.profile.data(), sizeof(recorded));
    return recorded == profile;
}

/// gow3: the light classification shader's variants that the cache holds from the other position
/// of GOW3_LIGHT_TILE_FIX (every cache of OWL 1.4.0 or older, or a start with the switch flipped)
/// are rebuilt here, at their own numbers, before the game starts. Their pipeline records then
/// load as before and the pipeline preload builds them: nothing is left for the first level.
/// Without this the precompile refused the old metas, removed their pipelines and the game
/// compiled the shader in the level's loading screen (one wait of 242 ms on an RTX 4090, the
/// first start after the update to 1.4.1). `perms`: one above the highest number of the program
/// in the cache. Reads one meta per number on every start; builds only when one is stale.
u32 RefreshLightTileVariants(const Shipped& shipped, const Shader::Profile& profile,
                             const std::filesystem::path& folder, size_t perms,
                             const Progress& progress) {
    constexpr u64 pgm = Shader::Optimization::LightTile::ClassifyShaderHash;
    auto& db = Storage::DataBase::Instance();
    const auto started = Clock::now();
    std::vector<Warmup::Variant> stale;
    std::unordered_set<u64> current; // the specializations held in this session's position
    for (size_t perm = 0; perm < perms; ++perm) {
        std::vector<u8> data;
        db.Load(Storage::BlobType::ShaderMeta, fmt::format("{:#018x}", HashCombine(pgm, u64(perm))),
                data);
        if (data.empty()) {
            continue;
        }
        try {
            Serialization::Archive ar{std::move(data)};
            Shader::Info info;
            Shader::StageSpecialization spec{};
            size_t perm_idx{};
            bool other = false;
            if (!ReadLightTileMeta(ar, info, spec, perm_idx, other) || perm_idx != perm) {
                continue;
            }
            auto bytes = Warmup::SpecBytes(spec);
            if (!other) {
                current.insert(XXH3_64bits(bytes.data(), bytes.size()));
                continue;
            }
            stale.push_back({.pgm_hash = pgm,
                             .hw_stage = u32(info.hw_stage),
                             .sw_stage = u32(info.sw_stage),
                             .perm = u32(perm),
                             .spv_hash = 0,
                             .spec = std::move(bytes)});
        } catch (const std::exception&) {
            // damaged: the precompile reports and removes it
        }
    }
    // (A variant the cache also holds in this position under another number is left alone: two
    // numbers for one variant are what the pipeline loader refuses.)
    std::erase_if(stale, [&](const Warmup::Variant& v) {
        return current.contains(XXH3_64bits(v.spec.data(), v.spec.size()));
    });
    if (stale.empty()) {
        return 0;
    }
    u32 files = 0;
    const auto code = LoadCode(shipped.index, WantedCode(stale), files, progress);
    Counts counts;
    u32 written = 0;
    {
        CrashGuard guard{folder};
        BuildAll(stale, code, profile, false, true, guard, counts, progress, {},
                 [&](Rebuilt& rebuilt) {
                     const Warmup::Variant& v = rebuilt.variant;
                     auto& spec = rebuilt.output.spec;
                     RegisterShaderBinary(std::move(rebuilt.output.spv), v.pgm_hash, v.perm);
                     RegisterShaderMeta(*rebuilt.output.info, spec.fetch_shader_data, spec,
                                        HashCombine(v.pgm_hash, u64(v.perm)), v.perm);
                     ++written;
                 });
    }
    db.Flush();
    std::printf("Shader warm-up: light tile fix %s: rebuilt %u of %zu light classification "
                "variants written with it %s, in %.2f s (%u game files read): %s\n",
                Shader::Toggles::LightTileBoundsFix() ? "on" : "off (GOW3_LIGHT_TILE_FIX=0)",
                written, stale.size(), Shader::Toggles::LightTileBoundsFix() ? "off" : "on",
                Seconds(started), files, Describe(counts).c_str());
    std::fflush(stdout);
    return written;
}

/// Seeded pipeline records until the warm-up that builds them has finished once: two starts
/// that end before it does remove them (a record this GPU cannot build would otherwise end every
/// start).
class SeedMarker {
public:
    explicit SeedMarker(const std::filesystem::path& folder) : path{folder / "seeding.pipelines"} {}

    void Set(u32 attempts, const std::vector<std::string>& names) const {
        if (std::FILE* file = std::fopen(path.string().c_str(), "wb")) {
            std::fprintf(file, "%u\n", attempts);
            for (const auto& name : names) {
                std::fprintf(file, "%s\n", name.c_str());
            }
            std::fclose(file);
        }
    }
    /// True when seeded records are still to be built (by the blocking warm-up).
    bool Retry() const {
        std::vector<u8> bytes;
        if (!Warmup::ReadWholeFile(path, bytes)) {
            return false;
        }
        std::vector<std::string> lines(1);
        for (const u8 c : bytes) {
            if (c == '\n') {
                lines.emplace_back();
            } else {
                lines.back() += char(c);
            }
        }
        const u32 attempts = u32(std::strtoul(lines[0].c_str(), nullptr, 10)) + 1;
        std::vector<std::string> names{lines.begin() + 1, lines.end()};
        std::erase(names, std::string{}); // the file may have been cut short
        if (attempts <= 2) {
            Set(attempts, names);
            return true;
        }
        for (const auto& name : names) {
            Storage::DataBase::Instance().Remove(Storage::BlobType::PipelineKey, name);
        }
        Clear();
        std::printf("Shader warm-up: the game ended twice before the seeded pipelines were built; "
                    "%zu records removed\n",
                    names.size());
        return false;
    }
    void Clear() const {
        std::error_code error;
        std::filesystem::remove(path, error);
    }

private:
    std::filesystem::path path;
};

/// Seeding is on by default (it fills an EMPTY cache, so it runs once for a new player, and a cache
/// that was never seeded: Warmup::IsLateSeed); GOW3_WARMUP_SEED=0 turns it off.
bool SeedOn() {
    const char* value = std::getenv("GOW3_WARMUP_SEED");
    return !value || !*value || std::strcmp(value, "0");
}

/// GOW3_WARMUP_LATE_SEED=0: a cache that is not empty and has no stamp is left alone (the 1.3 rule).
bool LateSeedOn() {
    const char* value = std::getenv("GOW3_WARMUP_LATE_SEED");
    return !value || !*value || std::strcmp(value, "0");
}

} // namespace

bool PipelineCache::ShaderWarmupRequested() {
    return Env("GOW3_WARMUP_VERIFY") || SeedOn();
}

void PipelineCache::ShaderWarmupBuilt() {
    if (SeedOn() && Storage::DataBase::Instance().IsOpened()) {
        SeedMarker{Storage::DataBase::Instance().Folder()}.Clear();
    }
}

bool PipelineCache::RunShaderWarmup(const Progress& progress) {
    const char* verify = Env("GOW3_WARMUP_VERIFY");
    const bool seed = SeedOn();
    if (!EmulatorSettings.IsPipelineCacheEnabled()) {
        std::printf("Shader warm-up: the pipeline cache is off\n");
        return false;
    }
    if (progress) {
        progress(0, 0, "Reading the game files");
    }
    // Opens the cache and writes its GPU profile; a cache of another GPU is cleared here.
    CheckCacheProfile();
    Warmup::LogMemory("at the start");
    auto& db = Storage::DataBase::Instance();
    if (!db.IsOpened() || !db.ConcurrentReads()) {
        std::printf("Shader warm-up: needs the cache as loose files\n");
        return false;
    }
    db.Flush();

    Shipped shipped;
    if (!LoadShipped(shipped)) {
        return false;
    }
    if (shipped.list.runtime_info_size != sizeof(Shader::RuntimeInfo)) {
        std::printf("Shader warm-up: the list is for another build (%u, %zu)\n",
                    shipped.list.runtime_info_size, sizeof(Shader::RuntimeInfo));
        return false;
    }
    const bool list_checkable = SameBuildAndGpu(shipped.list, profile);
    const auto& folder = db.Folder();
    // Before the seed and the pipeline preload: the pipelines of a rebuilt variant are preloaded.
    if (const auto light =
            next_permutation.find(Shader::Optimization::LightTile::ClassifyShaderHash);
        light != next_permutation.end()) {
        RefreshLightTileVariants(shipped, profile, folder, light->second, progress);
    }

    if (verify) {
        const auto started = Clock::now();
        const bool from_list = !std::strcmp(verify, "list");
        const std::vector<Warmup::Variant> cached =
            from_list ? std::vector<Warmup::Variant>{} : HeldVariants();
        const auto& variants = from_list ? shipped.list.variants : cached;
        u32 files = 0;
        const auto code = LoadCode(shipped.index, WantedCode(variants), files);
        std::printf("Shader warm-up verify: %zu variants of the %s; %zu shaders from %u game "
                    "files in %.1f s\n",
                    variants.size(), from_list ? "list" : "cache", code.size(), files,
                    Seconds(started));
        std::fflush(stdout);
        const auto built = Clock::now();
        CrashGuard guard{folder};
        Counts counts;
        BuildAll(variants, code, profile, !from_list || list_checkable, false, guard, counts,
                 progress, folder / "warmup-verify", [](Rebuilt&) {});
        std::printf("Shader warm-up verify: %zu variants in %.1f s: %s\n", variants.size(),
                    Seconds(built), Describe(counts).c_str());
        std::fflush(stdout);
    }
    if (!seed) {
        return false;
    }

    const SeedMarker marker{folder};
    const auto stamp_path = folder / "seeded.stamp";
    const auto motion_stamp_path = folder / "seeded-motion.stamp";
    const auto state_path = folder / "seeding.state";
    const std::string stamp =
        fmt::format("list {:016x} binary {} game {}\n", shipped.list_hash,
                    ShaderBinaryVersionInUse(), shipped.list.game_version);
    std::vector<u8> bytes;
    std::error_code error;
    // A cache seeded by an older list (the same build and game, another list): the new list's
    // missing recipes are added once ("top-up"); the player's own entries are never touched.
    bool topup = false;
    // The list's motion-vector shaders can only be built while the object-motion buffers exist (an
    // upscaler or frame generation is on). A cache seeded without them gets them once, as a top-up,
    // at the first start that has the buffers.
    const bool motion_buffers = MotionPreload::Enabled();
    bool motion_topup = false;
    bool refill = false;
    const auto refill_path = folder / "seed-refills.txt";
    unsigned refills = 0;
    if (std::vector<u8> text; Warmup::ReadWholeFile(refill_path, text) && !text.empty()) {
        refills = unsigned(text[0] - '0');
    }
    bool stamped = Warmup::ReadWholeFile(stamp_path, bytes);
    if (stamped && Warmup::IsOtherShaderVersion(
                       {reinterpret_cast<const char*>(bytes.data()), bytes.size()}, stamp)) {
        // What it holds was built by another shader version (an update, or a compatibility switch):
        // nothing of it loads, and it used to be left that way, without a seed.
        std::printf("Shader warm-up seed: this cache is from another shader version: starting it again\n");
        std::fflush(stdout);
        std::vector<u8> profile_data;
        db.Load(Storage::BlobType::ShaderProfile, "profile", profile_data);
        std::vector<u8> layout;
        const bool had_layout = Warmup::ReadWholeFile(folder / "keys.layout", layout);
        db.Clear();
        if (!profile_data.empty()) {
            db.Save(Storage::BlobType::ShaderProfile, "profile", std::move(profile_data));
        }
        if (had_layout) {
            if (std::FILE* file = std::fopen((folder / "keys.layout").string().c_str(), "wb")) {
                std::fwrite(layout.data(), 1, layout.size(), file);
                std::fclose(file);
            }
        }
        next_permutation.clear();
        disk_programs.clear();
        stamped = false;
    }
    if (stamped) {
        const std::string_view old_stamp{reinterpret_cast<const char*>(bytes.data()), bytes.size()};
        if (old_stamp == stamp) {
            std::vector<u8> motion_bytes;
            Warmup::ReadWholeFile(motion_stamp_path, motion_bytes);
            const std::string_view motion_stamp{reinterpret_cast<const char*>(motion_bytes.data()),
                                                motion_bytes.size()};
            const size_t have = db.CountBlobs(Storage::BlobType::PipelineKey);
            refill = PipelineKeyVersionInUse() == shipped.list.key_version &&
                     Warmup::IsRefill(have, shipped.list.pipeline_keys.size(), refills);
            if (refill) {
                std::printf("Shader warm-up seed: %zu of the list's %zu pipelines are left in this cache: "
                            "filling it again\n",
                            have, shipped.list.pipeline_keys.size());
            } else if (!Warmup::NeedsMotionTopUp(stamp, motion_stamp, motion_buffers)) {
                if (have >= shipped.list.pipeline_keys.size() / 2) {
                    std::filesystem::remove(refill_path, error);
                }
                std::printf("Shader warm-up seed: this cache was seeded already\n");
                return marker.Retry();
            }
            motion_topup = !refill;
        }
        topup = refill || motion_topup || Warmup::IsTopUp(old_stamp, stamp);
    }
    const bool interrupted = std::filesystem::exists(state_path, error);
    // gow3: a cache that was never seeded gets the list now, as a top-up (which never touches the
    // player's own entries): a PC that once started in low memory mode was left without the seed
    // for good, because that start's own shaders made the cache "not empty".
    bool late = false;
    if (!interrupted && !topup && (db.CountBlobs(Storage::BlobType::ShaderBinary) ||
                         db.CountBlobs(Storage::BlobType::PipelineKey))) {
        late = LateSeedOn() && Warmup::IsLateSeed(stamped, interrupted, false);
        if (!late) {
            std::printf("Shader warm-up seed: the cache is not empty, nothing seeded\n");
            return marker.Retry();
        }
        topup = true;
    }
    const auto write_text = [](const std::filesystem::path& path, const std::string& text) {
        if (std::FILE* file = std::fopen(path.string().c_str(), "wb")) {
            std::fwrite(text.data(), 1, text.size(), file);
            std::fclose(file);
        }
    };
    if (refill) {
        write_text(refill_path, std::to_string(refills + 1) + "\n");
    }
    // (A top-up needs no state file: run again it skips what it wrote, by the cache's own contents.
    // Continuing it as an interrupted first seed would take the player's variants for the list's.)
    if (!topup) {
        write_text(state_path, stamp);
    }

    const auto started = Clock::now();
    const auto& variants = shipped.list.variants;
    u32 files = 0;
    // Stage hash -> whether it has vertex attributes (the pipelines that can be written).
    std::unordered_map<u64, bool> available;
    std::vector<const Warmup::Variant*> missing;
    std::vector<Warmup::Variant> to_build;
    u32 kept = 0, elsewhere = 0, renumbered = 0;
    CacheHoldings cached;
    // gow3 (RAM5): a top-up uses the cache's numbers (Warmup::TopUpNumbers). `moved`: the list's
    // stage hash -> the stage hash in this cache, for every variant whose number differs.
    std::unordered_map<u64, u64> moved;
    std::optional<Warmup::TopUpNumbers> numbers;
    // Top-up: the names of the SPIR-V files the cache holds. (Block b21: a top-up of 10423 variants
    // took 70 s, nearly all of it opening each .meta twice and each .spv once, 4 ms a file on a
    // busy PC. Each .meta is read once now, on the prefetch threads as well, and no .spv at all:
    // a blob is written beside and renamed into place, so a name with a whole shader's size is a
    // whole file. An empty or cut file, as a build before that rule could leave, is built again.)
    std::unordered_set<std::string> binaries;
    if (topup && !interrupted) {
        const auto reading = Clock::now();
        db.StartPrefetch();
        cached = CachedSpecs(progress);
        numbers.emplace(variants);
        db.ForEachBlobSize(Storage::BlobType::ShaderBinary,
                           [&](std::string_view name, u64 bytes) {
                               if (Warmup::WholeBinary(bytes)) {
                                   binaries.emplace(name);
                               }
                           });
        std::printf("Shader warm-up seed: read what the cache holds in %.1f s (%zu shader files)\n",
                    Seconds(reading), binaries.size());
        std::printf("Shader warm-up seed: %s: adding what the cache lacks (%zu variants in it)\n",
                    late           ? "this cache was never seeded (a start in low memory mode or an "
                                     "older version filled it)"
                    : motion_topup ? "this cache was seeded without the motion-vector shaders (no "
                                     "upscaler or frame generation then)"
                    : refill       ? "most of its pipelines were gone"
                                   : "a newer list than this cache was seeded with",
                    cached.specs.size());
        std::fflush(stdout);
    }
    for (const Warmup::Variant& v : variants) {
        // The variant's number in this cache: the list's, unless a top-up finds the cache's own
        // numbering in the way. The player's cache may have this number for another variant, or
        // this variant under another number (the game numbers them as it meets them). Nothing of
        // the player's is touched, and no variant is ever written under two numbers (the pipeline
        // loader refuses that): the list's pipelines are written with the cache's numbers instead.
        u32 perm = v.perm;
        if (numbers) {
            // A fresh number must be above every number the program has in the cache, or the
            // list's variant would overwrite a player's. next_permutation is one above the highest
            // shader file's (CheckCacheProfile, at the top of this function: tests/
            // test_seed_source_order.py keeps it there), and the metas this top-up has just read
            // say the same for a variant whose shader file is missing.
            auto& next = next_permutation[v.pgm_hash];
            if (const auto own = cached.next.find(v.pgm_hash); own != cached.next.end()) {
                next = std::max<size_t>(next, own->second);
            }
            const auto at = cached.specs.find(HashCombine(v.pgm_hash, u64(v.perm)));
            const auto held = cached.held.find(CacheHoldings::Pair(v.pgm_hash, v.spec));
            perm = numbers
                       ->Place(v, at == cached.specs.end() ? nullptr : &at->second,
                               held == cached.held.end() ? std::nullopt
                                                         : std::optional<u32>{held->second},
                               next)
                       .perm;
        }
        const u64 perm_hash = HashCombine(v.pgm_hash, u64(perm));
        // Whether the cache holds this variant with its SPIR-V, at its number in this cache. After an
        // interruption both files are read; a top-up knows it from what it has read already.
        bool held = false;
        if (interrupted || topup) {
            const std::string binary = ShaderBinaryName(v.pgm_hash, perm);
            if (interrupted) {
                std::vector<u8> meta;
                std::vector<u32> spv;
                db.Load(Storage::BlobType::ShaderMeta, fmt::format("{:#018x}", perm_hash), meta);
                if (!meta.empty()) {
                    db.Load(Storage::BlobType::ShaderBinary, binary, spv);
                }
                held = !spv.empty();
            } else {
                held = cached.specs.contains(perm_hash) && binaries.contains(binary);
            }
        }
        Shader::StageSpecialization recorded{};
        if (!held || !Warmup::ReadSpec(v.spec, recorded)) {
            to_build.push_back(v);
            to_build.back().perm = perm;
            continue;
        }
        // A motion-vector shader the cache holds is offered to the list's pipelines only while
        // its buffers exist: without them the pipeline loader refuses its record.
        if (!motion_buffers && Shader::HwStage(v.hw_stage) == Shader::HwStage::Vertex &&
            recorded.runtime_info.hw.vs.motion_vectors) {
            continue;
        }
        // Written before the interruption, or by the player's own play (a top-up).
        available.emplace(perm_hash, recorded.fetch_shader_data.has_value());
        auto& next = next_permutation[v.pgm_hash];
        next = std::max<size_t>(next, perm + 1);
        ++kept;
    }
    if (numbers) {
        moved = std::move(numbers->moved);
        elsewhere = numbers->elsewhere;
        renumbered = numbers->renumbered;
    }

    // Only the shaders still to be built are read from the game files (a top-up needs few).
    const auto code = LoadCode(shipped.index, WantedCode(to_build), files, progress);
    std::printf("Shader warm-up seed: list %zu variants, %zu pipelines; %zu variants to build, %zu "
                "shaders from %u game files in %.1f s%s%s\n",
                variants.size(), shipped.list.pipeline_keys.size(), to_build.size(), code.size(),
                files, Seconds(started), interrupted ? " (continuing an interrupted run)" : "",
                late ? " (late seed)" : topup ? " (top-up)" : "");
    std::fflush(stdout);

    Warmup::LogMemory("after reading the game files");
    const auto built = Clock::now();
    Counts counts;
    u32 written = 0;
    {
        CrashGuard guard{folder};
        // Motion shaders too (BuildAll leaves them out while their buffers do not exist). In a
        // top-up the rule above covers them like any variant: CachedSpecs reads the motion
        // variants a played cache holds, so none is written a second time at another index.
        BuildAll(to_build, code, profile, list_checkable, true, guard, counts, progress, {},
                 [&](Rebuilt& rebuilt) {
                     const Warmup::Variant& v = rebuilt.variant;
                     const u64 perm_hash = HashCombine(v.pgm_hash, u64(v.perm));
                     auto& spec = rebuilt.output.spec;
                     const bool attributes = spec.fetch_shader_data.has_value();
                     if (Shader::HwStage(v.hw_stage) == Shader::HwStage::Geometry) {
                         spec.runtime_info.hw.gs.vs_copy = {}; // a pointer into this process
                     }
                     RegisterShaderBinary(std::move(rebuilt.output.spv), v.pgm_hash, v.perm);
                     RegisterShaderMeta(*rebuilt.output.info, spec.fetch_shader_data, spec,
                                        perm_hash, v.perm);
                     available.emplace(perm_hash, attributes);
                     auto& next = next_permutation[v.pgm_hash];
                     next = std::max<size_t>(next, v.perm + 1);
                     ++written;
                 });
    }

    Warmup::LogMemory("after building the shaders");
    // The pipeline keys whose stages are all there.
    u32 existing = 0, no_stage = 0, no_layout = 0, unreadable = 0, renamed_pipelines = 0;
    std::unordered_set<std::string> have_pipelines;
    if (topup) {
        db.ForEachBlobName(Storage::BlobType::PipelineKey,
                           [&](std::string_view name) { have_pipelines.emplace(name); });
    }
    std::vector<std::string> records;
    std::vector<std::vector<u8>> blobs;
    u32 keys_seen = 0;
    for (const auto& blob : shipped.list.pipeline_keys) {
        if (progress) {
            progress(keys_seen++, u32(shipped.list.pipeline_keys.size()), "Writing pipelines");
        }
        try {
            Serialization::Archive ar{std::vector<u8>{blob}};
            Serialization::Reader reader{ar};
            u32 version{}, is_compute{};
            reader.Read(version);
            if (version != shipped.list.key_version) {
                ++unreadable;
                continue;
            }
            reader.Read(is_compute);
            bool complete = true, attributes = false, renamed = false;
            // (The stage hash in this cache: a top-up may have the variant under another number.)
            const auto need = [&](u64 hash) {
                if (const auto to = moved.find(hash); to != moved.end()) {
                    hash = to->second;
                    renamed = true;
                }
                const auto it = available.find(hash);
                complete &= it != available.end();
                attributes |= it != available.end() && it->second;
                return hash;
            };
            std::string name;
            std::vector<u8> record{blob};
            // The key follows the version and the kind, byte for byte (RegisterPipelineData).
            const size_t key_at = 2 * sizeof(u32);
            if (is_compute) {
                ComputePipelineKey key{};
                key.Deserialize(ar);
                key.value = need(key.value);
                name = fmt::format("c_{:#018x}", key.value);
                if (renamed) {
                    std::memcpy(record.data() + key_at, &key.value, sizeof(key.value));
                }
            } else {
                GraphicsPipelineKey key{};
                key.Deserialize(ar);
                for (auto& hash : key.stage_hashes) {
                    if (hash) {
                        hash = need(hash);
                    }
                }
                name = fmt::format("g_{:#018x}", std::hash<GraphicsPipelineKey>{}(key));
                if (renamed) {
                    std::memcpy(record.data() + key_at, &key, sizeof(key));
                }
            }
            renamed_pipelines += renamed && complete;
            // Without dynamic vertex input the key must carry this GPU's attribute layout.
            const auto use =
                Warmup::ClassifyRecipe(complete, attributes, instance.IsVertexInputDynamicState());
            no_stage += use == Warmup::RecipeUse::MissingStage;
            no_layout += use == Warmup::RecipeUse::NeedsVertexLayout;
            if (use == Warmup::RecipeUse::Write) {
                if (topup && have_pipelines.contains(name)) {
                    ++existing;
                    continue;
                }
                records.push_back(std::move(name));
                blobs.push_back(std::move(record));
            }
        } catch (const std::exception&) {
            ++unreadable;
        }
    }
    marker.Set(0, records);
    for (size_t i = 0; i < records.size(); ++i) {
        db.Save(Storage::BlobType::PipelineKey, records[i], std::move(blobs[i]));
    }
    db.Flush();
    write_text(stamp_path, stamp);
    if (motion_buffers) {
        write_text(motion_stamp_path, stamp);
    }
    std::filesystem::remove(state_path, error);
    std::printf("Shader warm-up seed: wrote %u shaders (%u kept) and %zu of %zu pipelines in "
                "%.1f s: %s\n",
                written, kept, records.size(), shipped.list.pipeline_keys.size(), Seconds(built),
                Describe(counts).c_str());
    if (counts.motion_built) {
        std::printf("Shader warm-up seed: %u motion-vector shaders built for this session's buffer "
                    "addresses (a later session moves them to its own)\n",
                    counts.motion_built);
    }
    std::printf("Shader warm-up seed: pipelines left out: %u need a shader that could not be built "
                "here, %u need this GPU's vertex layout (no dynamic vertex input), %u unreadable\n",
                no_stage, no_layout, unreadable);
    if (topup) {
        std::printf("Shader warm-up seed: top-up: the cache has %u of the list's variants under "
                    "another number, and another variant at the number of %u more (those were "
                    "written under a new number): %u pipelines use the cache's numbers; %u "
                    "pipelines were there already\n",
                    elsewhere, renumbered, renamed_pipelines, existing);
    }
    std::fflush(stdout);
    Warmup::LogMemory("after the seed");
    return true;
}

} // namespace Vulkan
