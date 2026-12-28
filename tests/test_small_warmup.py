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
        self.assertIn('if (used_before_read || g_warmup_gate.StoppedForReader(wait_idle)) {', serialization)
        self.assertEqual(serialization.count('used_before_read'), 3)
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
        self.assertIn('Warmup::LogSmallMemory(small_kept, small_fill ? small_on_disk : 0, small_left)', text)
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
        skip = text.index('if (small_fill && listed && (prepare || !g_warmup_used_phase)) {')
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

    def test_seed_reads_blocks_and_seeds_late(self):
        text = source('vk_warmup.cpp')
        self.assertIn('Warmup::ExtractShaders(GameFile(name), patch, shaders, &stats)', text)
        self.assertIn('GOW3_WARMUP_WHOLE_FILES', text)
        self.assertIn('Warmup::IsLateSeed(stamped, interrupted, false)', text)
        self.assertIn('if (!topup) {\n        write_text(state_path, stamp);', text)


if __name__ == '__main__':
    unittest.main()
