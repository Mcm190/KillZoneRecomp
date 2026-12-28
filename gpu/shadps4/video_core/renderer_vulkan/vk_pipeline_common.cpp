// SPDX-FileCopyrightText: Copyright 2024 shadPS4 Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#include <span>
#include <thread>
#include <chrono>

#include <boost/container/small_vector.hpp>
#include <boost/container/static_vector.hpp>

#include "common/logging/log.h"
#include "shader_recompiler/resource.h"
#include "video_core/renderer_vulkan/vk_instance.h"
#include "video_core/renderer_vulkan/vk_pipeline_cache.h"
#include "video_core/renderer_vulkan/vk_pipeline_common.h"
#include "video_core/renderer_vulkan/vk_pipeline_fallback.h"
#include "video_core/renderer_vulkan/vk_scheduler.h"
#include "common/path_util.h"
#include "video_core/renderer_vulkan/vk_wave_stats.h"
#include <bit>
#include <unordered_map>
#include <unordered_set>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <mutex>

namespace Vulkan {

Pipeline::Pipeline(const Instance& instance_, Scheduler& scheduler_, DescriptorHeap& desc_heap_,
                   const Shader::Profile& profile_, vk::PipelineCache pipeline_cache,
                   bool is_compute_ /*= false*/)
    : instance{instance_}, scheduler{scheduler_}, desc_heap{desc_heap_}, profile{profile_},
      is_compute{is_compute_} {}

Pipeline::~Pipeline() = default;

bool RetryPipelineCreation(vk::Result result, u32 attempt, std::string_view kind,
                           std::string_view name, u32 max_attempts) {
    // With the driver's cache cold, as after a driver update, the compiler threads build
    // hundreds of pipelines at once while the game loads, and the driver fails one of them now
    // and then (unknown error, or out of memory on 4 GB cards), which ended the game. Building it
    // again a little later can succeed. How often: PipelineFallback::Attempts; a pipeline that
    // still fails is made another way, then skipped (vk_pipeline_fallback.h).
    const bool may_recover = result == vk::Result::eErrorUnknown ||
                             result == vk::Result::eErrorOutOfHostMemory ||
                             result == vk::Result::eErrorOutOfDeviceMemory ||
                             result == vk::Result::eErrorInitializationFailed;
    if (!may_recover || attempt >= max_attempts) {
        return false;
    }
    // The first attempt's line says which pipeline it is: should the driver end the process in
    // a later attempt, this is the last word on it.
    const std::string subject = attempt == 1 ? PipelineFallback::SubjectText() : std::string{};
    LOG_WARNING(Render_Vulkan, "gow3: creating {} pipeline {} failed with {} (attempt {} of {}), "
                "trying again{}{}", kind, name, vk::to_string(result), attempt, max_attempts,
                subject.empty() ? "" : "; pipeline ", subject);
    std::this_thread::sleep_for(
        std::chrono::milliseconds{PipelineFallback::g_retry_delay_ms.load()} * attempt);
    return true;
}

namespace PipelineFallback {
namespace {
std::atomic<u32> rebuilt_lines{0}, preload_lines{0}, draw_lines{0}, again_lines{0}, retry_lines{0};
/// A line on the error output, past the logger (it keeps the first 20 messages of a source line).
void WriteLine(const std::string& line) {
    std::fprintf(stderr, "%s\n", line.c_str());
    std::fflush(stderr);
}
/// The pipelines the game needed and did not get (NoteSkipped with a hash).
struct SkippedPipeline {
    u32 failures = 0;
    bool asked = false; ///< RetryState answered Now since the last failure
    std::chrono::steady_clock::time_point next{};
};
std::mutex skipped_mutex;
std::unordered_map<u64, SkippedPipeline> skipped_pipelines;
/// The pipelines the driver refused when the preload asked for them, and when a draw did
/// (Reject).
std::unordered_set<u64> preload_refused, draw_refused;
/// The summary line at 1, 2, 4, 8, ... events: every session with one has it, none is flooded.
void ReportAtPowersOfTwo() {
    const u32 events = g_state.rejected.load() + g_state.rebuilt.load();
    if (std::has_single_bit(events)) {
        Report();
    }
}
} // namespace

void NoteDriver(const Instance& instance) {
    if (DriverTag()) {
        return;
    }
    static std::once_flag once;
    std::call_once(once, [&instance] {
        const auto chain = instance.GetPhysicalDevice()
                               .getProperties2<vk::PhysicalDeviceProperties2,
                                               vk::PhysicalDeviceDriverProperties>();
        const auto& driver = chain.get<vk::PhysicalDeviceDriverProperties>();
        const u32 version = instance.GetDriverVersion();
        SetDriver(instance.GetVendorID(), instance.GetDeviceID(), u32(driver.driverID), version,
                  fmt::format("driver {} {} (driverVersion {:#x}, driverID {}), GPU {} "
                              "({:04x}:{:04x})",
                              driver.driverName.data(), driver.driverInfo.data(), version,
                              u32(driver.driverID), instance.GetModelName(),
                              instance.GetVendorID(), instance.GetDeviceID()));
    });
}

void LogRebuilt(std::string_view kind, std::string_view name, Variant failed,
                std::string_view failed_result, Variant worked, bool dropped) {
    g_state.rebuilt.fetch_add(1, std::memory_order_relaxed);
    if (dropped) {
        g_state.dropped.fetch_add(1, std::memory_order_relaxed);
    }
    if (LogThis(rebuilt_lines)) {
        const bool cached = failed == Variant::Restore || failed == Variant::Cached;
        const std::string subject = SubjectText();
        LOG_WARNING(Render_Vulkan,
                    "gow3: {}{} pipeline {} rejected by the driver {} ({}){}, rebuilt {}{}{}; {}",
                    cached ? "cached " : "", kind, name, Name(failed), failed_result,
                    dropped ? ", its saved file was dropped" : "", Name(worked),
                    subject.empty() ? "" : "; pipeline ", subject, DriverText());
    }
    ReportAtPowersOfTwo();
}

Rejected Reject(std::string_view kind, u64 hash, std::string_view result, bool preload,
                std::string_view note) {
    g_state.rejected.fetch_add(1, std::memory_order_relaxed);
    if (hash) {
        std::scoped_lock lock{skipped_mutex};
        (preload ? preload_refused : draw_refused).insert(hash);
    }
    std::string name = SubjectText();
    if (name.empty()) {
        name = fmt::format("{:#x}", hash);
    }
    if (!note.empty()) {
        name += fmt::format(" ({})", note);
    }
    const u32 game_run =
        preload ? 0 : g_state.game_rejected.fetch_add(1, std::memory_order_relaxed) + 1;
    ReportAtPowersOfTwo();
    if (game_run == HopelessRun && g_state.made.load(std::memory_order_relaxed) == 0) {
        // The driver has made no pipeline at all and rejected every one the game asked for:
        // nothing can be drawn. A line that says so instead of a game with an empty picture.
        const std::string line = fmt::format(
            "STOP: the GPU driver could not create any of the {} pipelines the game asked for "
            "(the last one: {} pipeline {}, answer {}); {}. Update the GPU driver or reinstall "
            "it cleanly, restart the PC and start the game again.",
            HopelessRun, kind, name, result, DriverText());
        if (const auto hook = g_on_hopeless.load()) {
            hook(line);
        } else {
            Report();
            std::fflush(stdout);
            std::fprintf(stderr, "%s\n", line.c_str());
            std::fflush(stderr);
            std::_Exit(23);
        }
    }
    return Rejected{fmt::format("driver refused {} pipeline {} in every way (last answer {}); {}",
                                kind, name, result, DriverText())};
}

void ForgetSkipped() {
    std::scoped_lock lock{skipped_mutex};
    skipped_pipelines.clear();
    preload_refused.clear();
    draw_refused.clear();
}

bool RefusedBefore(u64 hash) {
    std::scoped_lock lock{skipped_mutex};
    return skipped_pipelines.contains(hash) || preload_refused.contains(hash) ||
           draw_refused.contains(hash);
}

u32 TimesSkipped(u64 hash) {
    std::scoped_lock lock{skipped_mutex};
    const auto it = skipped_pipelines.find(hash);
    return it == skipped_pipelines.end() ? 0 : it->second.failures;
}

Retry RetryState(u64 hash, std::chrono::steady_clock::time_point now) {
    u32 failures;
    {
        std::scoped_lock lock{skipped_mutex};
        const auto it = skipped_pipelines.find(hash);
        if (it == skipped_pipelines.end() || it->second.failures >= MaxTries) {
            return Retry::Never;
        }
        if (it->second.asked || now < it->second.next) {
            return Retry::Wait;
        }
        it->second.asked = true;
        failures = it->second.failures;
    }
    if (LogThis(retry_lines)) {
        LOG_WARNING(Render_Vulkan, "gow3: pipeline {:#x} that could not be made is tried again "
                    "(try {} of {})", hash, failures + 1, MaxTries);
    }
    return Retry::Now;
}

void NoteSkipped(std::string_view kind, u64 hash, std::string_view why,
                 std::chrono::steady_clock::time_point now) {
    g_state.skipped.fetch_add(1, std::memory_order_relaxed);
    if (!hash) {
        // The preload's: `why` names the pipeline and the driver.
        if (LogThis(preload_lines, RefusedInFull)) {
            WriteLine(fmt::format("gow3: {}: left out of the preload, the game makes it again if "
                                  "a draw needs it", why));
        }
        return;
    }
    u32 failures;
    {
        std::scoped_lock lock{skipped_mutex};
        auto& entry = skipped_pipelines[hash];
        failures = ++entry.failures;
        entry.asked = false;
        entry.next = now + std::chrono::seconds{RetryAfterS(failures)};
    }
    const std::string again =
        failures < MaxTries
            ? fmt::format("it is tried again in {} s (this was try {} of {})",
                          RetryAfterS(failures), failures, MaxTries)
            : fmt::format("it was tried {} times and stays left out in this session", failures);
    if (failures == 1) {
        // In full once per pipeline; its later tries get a short line.
        if (LogThis(draw_lines, RefusedInFull)) {
            WriteLine(fmt::format("gow3: {}: draw skipped, the game goes on; {}", why, again));
        }
    } else if (LogThis(again_lines, RefusedInFull)) {
        WriteLine(fmt::format("gow3: driver refused {} pipeline {:#x} again: draw skipped; {}",
                              kind, hash, again));
    }
    // The draws' refusals have their own 1, 2, 4, 8, ... (the preload's may be many more).
    if (std::has_single_bit(g_state.game_rejected.load(std::memory_order_relaxed))) {
        Report();
    }
}

void Report() {
    const u32 rejected = g_state.rejected.load(), rebuilt = g_state.rebuilt.load();
    const u32 events = rejected + rebuilt;
    const u64 draws = g_state.draws_skipped.load();
    if (events == 0 && draws == 0) {
        return;
    }
    const bool events_moved = g_state.reported.exchange(events) != events;
    const bool draws_moved = g_state.reported_draws.exchange(draws) != draws;
    if (!events_moved && !draws_moved) {
        return;
    }
    size_t for_preload, for_draw;
    {
        std::scoped_lock lock{skipped_mutex};
        for_preload = preload_refused.size();
        for_draw = draw_refused.size();
    }
    std::printf("Pipeline fallback: the driver refused %zu pipelines of the preload and %zu the "
                "game drew with in every way (%u refusals in all), %llu draws skipped; %u more "
                "pipelines were rejected one way and rebuilt another way (%u saved files "
                "dropped); %s\n",
                for_preload, for_draw, rejected, static_cast<unsigned long long>(draws), rebuilt,
                g_state.dropped.load(), DriverText().c_str());
    std::fflush(stdout);
}
} // namespace PipelineFallback



void Pipeline::BindResources(DescriptorWrites& set_writes, u32 count,
                             const Shader::PushData& push_data) const {
    const auto bind_point =
        IsCompute() ? vk::PipelineBindPoint::eCompute : vk::PipelineBindPoint::eGraphics;
    const auto stage_flags = IsCompute() ? vk::ShaderStageFlagBits::eCompute : AllGraphicsStageBits;
    const vk::PipelineLayout layout = *pipeline_layout;
    scheduler.Record([layout, stage_flags, push_data](vk::CommandBuffer cmdbuf) {
        cmdbuf.pushConstants(layout, stage_flags, 0u, sizeof(push_data), &push_data);
    });

    // Bind descriptor set.
    if (count == 0) {
        return;
    }
    const std::span<const vk::WriteDescriptorSet> writes{set_writes.data(), count};

    if (uses_push_descriptors) {
        if (!scheduler.IsRecordingDeferred()) {
            scheduler.Record([&](vk::CommandBuffer cmdbuf) {
                cmdbuf.pushDescriptorSetKHR(bind_point, layout, 0, writes);
            });
            return;
        }
        // Writes and the infos they point to are laid out in the recording chunk, with the
        // pointers already aimed at those copies: the command only carries a span.
        size_t bytes = writes.size() * sizeof(vk::WriteDescriptorSet) + 64;
        for (const auto& write : writes) {
            bytes += write.descriptorCount *
                         (sizeof(vk::DescriptorBufferInfo) + sizeof(vk::DescriptorImageInfo) +
                          sizeof(vk::BufferView)) +
                     32;
        }
        scheduler.ReserveRecordData(bytes);
        const auto recorded = scheduler.RecordData(writes);
        auto* patched = const_cast<vk::WriteDescriptorSet*>(recorded.data());
        for (size_t i = 0; i < recorded.size(); ++i) {
            auto& write = patched[i];
            if (write.pBufferInfo) {
                write.pBufferInfo = scheduler.RecordData(std::span{write.pBufferInfo, write.descriptorCount}).data();
            }
            if (write.pImageInfo) {
                write.pImageInfo = scheduler.RecordData(std::span{write.pImageInfo, write.descriptorCount}).data();
            }
            if (write.pTexelBufferView) {
                write.pTexelBufferView =
                    scheduler.RecordData(std::span{write.pTexelBufferView, write.descriptorCount}).data();
            }
        }
        scheduler.Record([bind_point, layout, recorded](vk::CommandBuffer cmdbuf) {
            cmdbuf.pushDescriptorSetKHR(bind_point, layout, 0, recorded);
        });
        return;
    }

    // Descriptor set updates are device calls: they stay on this thread.
    // The pool may hold more writes than this draw's (SetWritePool): drop them before the call
    // (no element is constructed, the vector only grows again in EnsureSetWrites).
    const auto desc_set = desc_heap.Commit(*desc_layout);
    set_writes.resize(count);
    for (auto& set_write : set_writes) {
        set_write.dstSet = desc_set;
    }
    instance.GetDevice().updateDescriptorSets(set_writes, {});
    scheduler.Record([bind_point, layout, desc_set](vk::CommandBuffer cmdbuf) {
        cmdbuf.bindDescriptorSets(bind_point, layout, 0, desc_set, {});
    });
}

std::string Pipeline::GetDebugString() const {
    std::string stage_desc;
    for (const auto& stage : stages) {
        if (stage) {
            const auto shader_name = PipelineCache::GetShaderName(stage->hw_stage, stage->pgm_hash);
            if (stage_desc.empty()) {
                stage_desc = shader_name;
            } else {
                stage_desc = fmt::format("{},{}", stage_desc, shader_name);
            }
        }
    }
    return stage_desc;
}

// gow3: one histogram for every pipeline of the process, reported to last_run.log on news and
// every 256 pipelines (vk_wave_stats.h). AMD reports width 0 for graphics executables, so on
// AMD the key also carries the physical VGPR count from VK_AMD_shader_info (it differs between
// wave32 and wave64), and the ISA of the first executables of each stage goes to
// <shaders>/wave_dumps/ (wave32 code manipulates EXEC with the _b32 forms).
void Pipeline::RecordWaveSizes() const {
    if (!instance.IsPipelineExecutableInfoEnabled() || !pipeline) {
        return;
    }
    const auto [result, executables] = instance.GetDevice().getPipelineExecutablePropertiesKHR(
        vk::PipelineInfoKHR{.pipeline = *pipeline});
    if (result != vk::Result::eSuccess) {
        return;
    }
    static std::mutex mutex;
    static WaveSizeHistogram histogram;
    std::scoped_lock lock{mutex};
    bool news = false;
    for (const vk::PipelineExecutablePropertiesKHR& executable : executables) {
        const std::string stages = vk::to_string(executable.stages);
        std::string key = stages;
        // One stage bit per query: the last stage of the executable (vk_wave_stats.h).
        const std::uint32_t stage_bit = AmdShaderInfoStageBit(
            is_compute ? static_cast<std::uint32_t>(vk::ShaderStageFlagBits::eCompute)
                       : static_cast<std::uint32_t>(executable.stages));
        if (instance.IsAmdShaderInfoEnabled() && stage_bit != 0) {
            const auto stage = static_cast<vk::ShaderStageFlagBits>(stage_bit);
            const auto [stats_result, stats] = instance.GetDevice().getShaderInfoAMD(
                *pipeline, stage, vk::ShaderInfoTypeAMD::eStatistics);
            std::string stats_line = "stats unavailable";
            std::optional<std::uint32_t> vgprs;
            if (stats_result == vk::Result::eSuccess &&
                stats.size() >= sizeof(vk::ShaderStatisticsInfoAMD)) {
                vk::ShaderStatisticsInfoAMD info{};
                std::memcpy(&info, stats.data(), sizeof(info));
                vgprs = info.numPhysicalVgprs;
                key += "/vgpr" + std::to_string(info.numPhysicalVgprs);
                stats_line = "physical vgprs " + std::to_string(info.numPhysicalVgprs) +
                             ", available " + std::to_string(info.numAvailableVgprs) +
                             ", used " + std::to_string(info.resourceUsage.numUsedVgprs) +
                             "; physical sgprs " + std::to_string(info.numPhysicalSgprs) +
                             ", used " + std::to_string(info.resourceUsage.numUsedSgprs) +
                             "; lds " + std::to_string(info.resourceUsage.ldsUsageSizeInBytes) +
                             "; workgroup " + std::to_string(info.computeWorkGroupSize[0]) +
                             "x" + std::to_string(info.computeWorkGroupSize[1]) + "x" +
                             std::to_string(info.computeWorkGroupSize[2]);
            }
            if (histogram.ShouldDump(key, 3)) {
                const auto [isa_result, isa] = instance.GetDevice().getShaderInfoAMD(
                    *pipeline, stage, vk::ShaderInfoTypeAMD::eDisassembly);
                if (isa_result == vk::Result::eSuccess && !isa.empty()) {
                    const auto dir =
                        Common::FS::GetUserPath(Common::FS::PathType::ShaderDir) / "wave_dumps";
                    std::error_code ec;
                    std::filesystem::create_directories(dir, ec);
                    const std::string name = WaveDumpFileName(
                        stages, vgprs, histogram.DumpsOf(key), executable.subgroupSize);
                    std::ofstream out(dir / name, std::ios::binary);
                    out << "key " << key << "\n" << stats_line << "\n";
                    out.write(reinterpret_cast<const char*>(isa.data()),
                              static_cast<std::streamsize>(isa.size()));
                }
            }
        }
        news |= histogram.Add(std::move(key), executable.subgroupSize);
    }
    if (histogram.EndPipeline(news)) {
        std::printf("GPU: wave sizes after %u pipelines: %s\n", histogram.Pipelines(),
                    histogram.Summary().c_str());
    }
}

} // namespace Vulkan
