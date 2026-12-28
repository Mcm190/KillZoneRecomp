#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""The small shader warm-up (owl-tools/research/RAM5-14.md): its wiring in the GPU sources.

The rules themselves are tested in tests/test_warmup_index.cpp (SizeForCommit, SmallPreloadStops, IsLateSeed,
ExtractShaders) and the launcher's side in tests/test_vram.py (warmup_mode).
"""
import re
import unittest
from pathlib import Path

VK = Path(__file__).resolve().parent.parent / 'gpu' / 'shadps4' / 'video_core' / 'renderer_vulkan'


def source(name):
    return (VK / name).read_text(encoding='utf-8').replace('\r\n', '\n')


class Wiring(unittest.TestCase):
    def test_presenter_runs_the_small_warmup_instead_of_nothing(self):
        text = source('vk_presenter.cpp')
        self.assertIn('Warmup::SizeNow()', text)
        none = text.index('Warmup::WarmupSize::None')
        small = text.index('Warmup::StartSmallWarmup()')
        seed = text.index('RunShaderWarmup(loading)')
        self.assertLess(none, small)
        self.assertLess(small, seed)                       # the seed still runs in the small warm-up
        # RAM5: under the small warm-up's need the pipelines the game used before are still preloaded
        # (no seed), and the preload ends after them.
        tiny = text.index('Warmup::StartTinyWarmup(')
        self.assertLess(none, tiny)
        self.assertLess(tiny, seed)
        # (A start that may be a prepare pass seeds in the tiny warm-up too: the pass builds the seed.)
        self.assertIn('if ((!tiny_warmup || prepare_allowed) && PipelineCache::ShaderWarmupRequested())', text)
        serialization = source('vk_pipeline_serialization.cpp')
        self.assertLess(serialization.index('pipelines the game used before go first'),
                        serialization.index('if (Warmup::TinyWarmup()) {\n        used_before_read = true;'))
        self.assertLess(serialization.index('used_before_read = true;'),
                        serialization.index('Storage::BlobType::PipelineKey, [&](std::string_view name, std::vector<u8>&& data)'))
        # The reader stops, not the jobs it has queued: they are still built. Under its line it first waits
        # for the pipelines that are being made and looks again (the memory they hold for a moment).
        self.assertIn('if (used_before_read ||\n                    g_warmup_gate.StoppedForReader(wait_idle, '
                      'num_total_pipelines)) {', serialization)
        # Its budget is counted and its line has a job's slack: the start of a preload holds 240 MiB for
        # a moment, which ended every tiny warm-up at its first record (run fin7).
        memory = source('vk_warmup_memory.h')
        self.assertIn('return TinyWarmup() ? TinyReaderStops(read, free, stop) : SmallPreloadStops(free, stop);',
                      memory)
        self.assertIn('return read >= TinyKeepPipelines || SmallPreloadStops(free_commit_mib, stop_mib, true);',
                      source('vk_warmup_files.cpp'))
        self.assertEqual(serialization.count('used_before_read'), 4)
        self.assertIn('Warm-up: small memory mode, %llu MiB of commit free', text)
        # The line the launcher's support file looks for when nothing ran is unchanged.
        self.assertIn('Warm-up: low memory mode, only %llu MiB of commit free', text)
        # Never the background warm-up (it keeps every pipeline alive).
        self.assertRegex(text, r'if \(!precompile &&\s+\(small_warmup \|\|')

    def test_preload_keeps_what_it_builds_and_stops(self):
        text = source('vk_pipeline_serialization.cpp')
        self.assertEqual(text.count('g_warmup_gate.Stopped()'), 2)       # both pool jobs (the reader: above)
        for job in re.findall(r'warmup_pool->Push\(\[.*?\n        \}\);', text, re.S):
            self.assertLess(job.index('g_warmup_gate.Stopped()'), job.index('std::make_unique<'))   # before it is built
            self.assertIn('++g_warmup_filled;', job[:job.index('std::make_unique<')])      # an explained empty slot
        self.assertIn('pool->Queued() >= Warmup::SmallBatch', text)      # a batch at a time
        # (The tiny warm-up's note counts what is listed as on disk: the game loads it from there.)
        self.assertIn('Warmup::LogSmallMemory(small_kept, small_fill ? small_on_disk : on_disk_before,\n'
                      '                               small_left);', text)
        memory = source('vk_warmup_memory.h')
        keep = memory[memory.index('bool Keep(bool used_before = true) {'):memory.index('bool Stopped() {')]
        # RAM5: the tiny warm-up keeps what it builds (a kept pipeline made from its shaders is the cheap
        # one) and stops at its line. The small one keeps the pipelines the game used before, down to the
        # keep line the presenter sets before it starts, and builds the others for the disk only.
        self.assertIn('if (TinyWarmup()) {\n            return true;', keep)
        self.assertIn('if (!used_before || keep_closed.load(std::memory_order_relaxed)) {\n                return false;',
                      keep)
        self.assertIn('SmallStepFor(true, CurrentMemoryUse().free_commit_mib', keep)
        self.assertIn(': SmallStopCommitMiB;', memory)
        presenter = source('vk_presenter.cpp')
        self.assertLess(presenter.index('Warmup::SetKeepLine('), presenter.index('Warmup::StartSmallWarmup()'))
        self.assertIn('OWL note: Windows\' memory limit is tight', memory)

    def test_what_is_on_disk_is_listed_and_not_read_again(self):
        text = source('vk_pipeline_serialization.cpp')
        # Both jobs know whether the game used the pipeline before; the graphics one lists its record once
        # the pipeline's binaries are on disk.
        jobs = re.findall(r'warmup_pool->Push\(\[.*?\n        \}\);', text, re.S)
        self.assertEqual(len(jobs), 2)
        for job in jobs:
            self.assertIn('used = g_warmup_used_phase', job)
            self.assertIn('g_warmup_gate.Keep(used)', job)
        graphics = next(job for job in jobs if 'GraphicsPipeline' in job)
        self.assertLess(graphics.index('g_warmup_gate.Keep(used)'), graphics.index('std::make_unique<'))
        self.assertLess(graphics.index('std::make_unique<'), graphics.index('if (PipelineBinaryCache::OnDisk()) {'))
        self.assertLess(graphics.index('g_warmup_gate.NoteFilled(std::move(record))'), graphics.index('if (!keep) {'))
        # The reader: a listed record that the game did not use is not read (before the batch wait and the
        # stop), and only the small warm-up skips it.
        # The list is per driver: the driver's tag is set before the list is read (it is 0 until then).
        self.assertLess(text.index('PipelineFallback::NoteDriver(instance);\n    std::unordered_set<std::string> filled_before;'),
                        text.index('Warmup::LoadFilled(Storage::DataBase::Instance().Folder(),'))
        self.assertEqual(text.count('PipelineFallback::DriverTag())'), 2)   # both reads of the list
        # The tiny warm-up reads nothing past the ones the game used, and counts a listed one as on disk.
        skip = text.index('if (listed && (prepare || !g_warmup_used_phase) &&\n'
                          '                    (small_fill || used_before_read)) {')
        self.assertIn('%u pipelines are ready, %u more are on "\n                    "disk (listed by an earlier start: '
                      'the game loads them from there when it "\n                    "needs them), %u were left', text)
        self.assertLess(skip, text.index('pool->Queued() >= Warmup::SmallBatch'))
        self.assertIn('const bool small_fill = Warmup::SmallWarmup() && !Warmup::TinyWarmup();', text)
        self.assertIn('g_warmup_record = listed ? std::string{} : std::string(name);', text)
        # (The loop that reads them: the last one; the prepare pass's count has one before it.)
        self.assertLess(text.index('g_warmup_used_phase = true;'), text.rindex('for (const auto& [name, count] : uses) {'))
        self.assertGreaterEqual(text.count('save_filled();'), 2)         # while it runs, and at the end
        # Every place that knows the file is there says so.
        self.assertEqual(text.count('thread_on_disk = true;'), 4)
        self.assertIn('thread_purpose = purpose;\n    thread_on_disk = false;', text)
        # The game's own pipelines, when commit is short: from their shaders where the driver's binaries
        # carry the big shared one; the slow-one guard stays in front.
        rule = text[text.index('bool FromShaders(const std::filesystem::path& directory) {'):]
        rule = rule[:rule.index('\n}')]
        self.assertLess(rule.index('game_shaders_slow.load'), rule.index('commit_tight.load'))
        # What ends it is a window of the game's pipelines that was slow together, not one hiccup.
        note = text[text.index('void NoteFromShaders(u64 ns) {'):]
        note = note[:note.index('std::scoped_lock lock{from_shaders_mutex};\n    from_shaders_window_ns')]
        self.assertIn('PipelineBinaryCache::GameFromShadersNote(game_window, game_window_ns, ns)', note)
        self.assertNotIn('GameFromShadersSlowNs', text)
        header = source('vk_pipeline_serialization.h')
        self.assertIn('constexpr u64 GameFromShadersSamples = 16;', header)
        self.assertIn("constexpr u64 GameFromShadersBudgetNs = 120'000'000;", header)
        self.assertIn('(commit_tight.load(std::memory_order_relaxed) && SharedKnown(directory))', rule)
        self.assertEqual(text.count('PipelineBinaryCache::SetTightCommit(Warmup::SmallWarmup());'), 2)

    def test_prepare_pass_builds_for_the_disk_and_starts_the_game_again(self):
        presenter = source('vk_presenter.cpp')
        # Allowed only where the game can be started again, with loose cache files, and not switched off.
        allowed = presenter[presenter.index('const bool prepare_allowed ='):]
        allowed = allowed[:allowed.index(';')]
        for part in ('!EmulatorSettings.IsPipelineCacheArchived()', 'Warmup::PrepareAllowed(warmup_size,',
                     '!std::strcmp(Warmup::MemoryMode(), "auto")',
                     'restart_command && *restart_command', 'Flag("GOW3_LAUNCHER_RESTART", false)',
                     '!EmulatorSettingsImpl::Flag("GOW3_WARMUP_PREPARE", true)'):
            self.assertIn(part, allowed)
        # The preload is told before it runs; the restart comes after the seed marker is cleared, and
        # the test switch ends the process instead.
        allow = presenter.index('Warmup::AllowPrepare();')
        warm = presenter.index('rasterizer->GetPipelineCache().WarmUp(loading);')
        built = presenter.index('rasterizer->GetPipelineCache().ShaderWarmupBuilt();')
        done = presenter.index('if (Warmup::PreparePass()) {')
        self.assertLess(allow, warm)
        self.assertLess(warm, built)
        self.assertLess(built, done)
        end = presenter[done:presenter.index('Presenter::~Presenter()')]
        self.assertLess(end.index('if (prepare_test) {\n            std::_Exit(0);'), end.index('runtime_restart();'))
        self.assertIn('extern "C" void runtime_restart(void);', presenter)
        # The preload decides with the records that are not listed, before it reads any.
        text = source('vk_pipeline_serialization.cpp')
        decide = text.index('if (track_uses && Warmup::PrepareIsAllowed()) {')
        self.assertLess(text.index('filled_before.insert(std::move(name));'), decide)
        self.assertLess(decide, text.index('const bool small_fill = Warmup::SmallWarmup() && !Warmup::TinyWarmup();'))
        block = text[decide:text.index('const bool prepare = Warmup::PreparePass();')]
        self.assertIn('Warmup::LoadPrepare(folder, after_prepare, floor);', block)
        self.assertIn('unlisted_before = count_unlisted(filled_before);', block)
        # What the game used before does not count: it is on disk, and every warm-up reads it.
        count = text[text.index('const auto count_unlisted = [&]'):decide]
        self.assertIn('unlisted += !used.contains(name) && !listed.contains(std::string(name));', count)
        self.assertLess(text.index('uses = Warmup::LoadUses(Storage::DataBase::Instance().Folder());'), decide)
        self.assertEqual(text.count('Warmup::LoadUses('), 1)
        self.assertIn('if (Warmup::PrepareWanted(true, after_prepare, unlisted_before, floor)) {\n            '
                      'Warmup::StartPrepare();', block)
        # The start after a prepare pass takes the mark away: the one after it may be one again.
        self.assertIn('if (after_prepare) {\n                Warmup::SavePrepare(folder, false, floor);', block)
        # It leaves its state: this was a prepare pass, and what it could not put on disk.
        self.assertIn('const u32 unlisted_after = count_unlisted(listed_now);', text)
        self.assertIn('Warmup::PrepareFloor(unlisted_after, g_warmup_gate.Filled(), stopped);', text)
        self.assertIn('Warmup::SavePrepare(folder, true, floor);', text)
        self.assertIn('const bool stopped = g_warmup_gate.WasStopped();', text)
        # It keeps nothing, has its own stop line and is not the tiny warm-up.
        memory = source('vk_warmup_memory.h')
        keep = memory[memory.index('bool Keep(bool used_before = true) {'):memory.index('bool Stopped() {')]
        self.assertLess(keep.index('if (PreparePass()) {\n            return false;'), keep.index('if (mode) {'))
        start = memory[memory.index('inline void StartPrepare() {'):memory.index('inline bool PreparePass() {')]
        for part in ('PrepareStopCommitMiB', 'g_small_stop_mib.store(', 'g_tiny_warmup.store(false);',
                     'g_prepare_pass.store(true);'):
            self.assertIn(part, start)

    def test_the_game_loads_what_the_warmup_left_on_disk(self):
        # A program the warm-up did not read (small or tiny warm-up, or none) is looked up on disk before the
        # game compiles it: it keeps its permutation index, so the pipeline's key and record are the ones a
        # prepare pass or an earlier start put on disk (a new index made a second record, left the prepared
        # binary unused and had the older records removed as conflicting by the next start).
        cache = source('vk_pipeline_cache.cpp')
        lookup = cache[cache.index('PipelineCache::Result PipelineCache::GetProgram('):]
        lookup = lookup[:lookup.index('std::optional<vk::ShaderModule> PipelineCache::ReplaceShader(')]
        program = lookup.index('if (it_pgm == program_cache.end() && LoadDiskProgram(params, runtime_info, binding)) {\n'
                               '        it_pgm = program_cache.find(params.hash);')
        self.assertLess(program, lookup.index('auto new_program = std::make_unique<Program>(hw_stage, sw_stage, params);'))
        permutation = lookup.index('LoadDiskPermutation(*program, params.hash, spec)) {')
        self.assertLess(lookup.index('it = std::ranges::find(program->modules, spec, &Program::Module::spec);'), permutation)
        self.assertLess(permutation, lookup.index('perm_idx = NewPermutationIndex(*program, params.hash);'))
        # Not while a compile of the program is pending, and not for a specialization that failed before.
        before = lookup[:permutation]
        self.assertIn('if (it == program->modules.end() && !program->pending &&\n'
                      '        std::ranges::find(program->failed_permutations, spec) ==\n'
                      '            program->failed_permutations.end() &&', before)
        text = source('vk_pipeline_serialization.cpp')
        # What is on disk is listed with the next free indices, for this position of the soft shadow switch.
        scan = text[text.index('bool PipelineCache::CheckCacheProfile() {'):text.index('size_t PipelineCache::NewPermutationIndex(')]
        self.assertIn('disk_programs.clear();', scan)
        self.assertIn('if (DiskLookupOn() && parsed.soft == SoftShadowVariant(parsed.hash)) {\n'
                      '                disk_programs[parsed.hash].indices.push_back(u32(parsed.index));', scan)
        self.assertIn('std::getenv("GOW3_DISK_PERMUTATIONS")', text)
        self.assertIn('!EmulatorSettings.IsPipelineCacheArchived();', text[text.index('bool DiskLookupOn() {'):
                                                                          text.index('struct DiskLookupCount {')])
        # A meta is taken only at its own index and for its own program; what the warm-up loaded is not read.
        metas = text[text.index('void PipelineCache::ReadDiskMetas('):text.index('bool PipelineCache::LoadDiskEntry(')]
        self.assertIn('fmt::format("{:#018x}", HashCombine(hash, u64(index)))', metas)
        self.assertIn('perm_idx == index &&\n                     info->pgm_hash == hash;', metas)
        self.assertIn('if (loaded && index < loaded->modules.size() && loaded->modules[index].module) {\n'
                      '            continue;', metas)
        self.assertIn('catch (const std::exception&)', metas)
        # The permutation goes in at its index, under the lock the workers read with.
        entry = text[text.index('bool PipelineCache::LoadDiskEntry('):text.index('bool PipelineCache::LoadDiskProgram(')]
        self.assertIn('ShaderBinaryName(hash, entry.index)', entry)
        self.assertLess(entry.index('std::unique_lock lock{programs_mutex};'),
                        entry.index('program.InsertPermut(module, std::move(entry.spec), entry.index);'))
        self.assertIn('entry.spec.info = &program.info;', entry)
        # A program is published only with the permutation the draw needs; never beside the background warm-up.
        whole = text[text.index('bool PipelineCache::LoadDiskProgram('):text.index('bool PipelineCache::LoadDiskPermutation(')]
        self.assertIn('if (found == disk_programs.end() || background) {\n        return false;', whole)
        self.assertLess(whole.index('const auto spec = Shader::StageSpecialization(info, runtime_info, profile, binding);'),
                        whole.index('loaded = LoadDiskEntry(disk, at, params.hash, *program);'))
        self.assertIn('if (loaded) {\n            std::unique_lock lock{programs_mutex};\n'
                      '            program_cache.emplace(params.hash, std::move(program));', whole)
        self.assertIn('Shader lookup on disk: %u programs and %u variants in all were found there', text)

    def test_seed_reads_blocks_and_seeds_late(self):
        text = source('vk_warmup.cpp')
        self.assertIn('Warmup::ExtractShaders(GameFile(name), patch, shaders, &stats)', text)
        self.assertIn('GOW3_WARMUP_WHOLE_FILES', text)
        self.assertIn('Warmup::IsLateSeed(stamped, interrupted, false)', text)
        self.assertIn('if (!topup) {\n        write_text(state_path, stamp);', text)


if __name__ == '__main__':
    unittest.main()
