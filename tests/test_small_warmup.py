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
        self.assertIn('if (!tiny_warmup && PipelineCache::ShaderWarmupRequested())', text)
        serialization = source('vk_pipeline_serialization.cpp')
        self.assertLess(serialization.index('pipelines the game used before go first'),
                        serialization.index('if (Warmup::TinyWarmup()) {\n        used_before_read = true;'))
        self.assertLess(serialization.index('used_before_read = true;'),
                        serialization.index('Storage::BlobType::PipelineKey, [&](std::string_view name'))
        # The reader stops, not the jobs it has queued: they are still built.
        self.assertIn('if (used_before_read || g_warmup_gate.Stopped()) {', serialization)
        self.assertEqual(serialization.count('used_before_read'), 3)
        self.assertIn('Warm-up: small memory mode, %llu MiB of commit free', text)
        # The line the launcher's support file looks for when nothing ran is unchanged.
        self.assertIn('Warm-up: low memory mode, only %llu MiB of commit free', text)
        # Never the background warm-up (it keeps every pipeline alive).
        self.assertRegex(text, r'if \(!precompile &&\s+\(small_warmup \|\|')

    def test_preload_keeps_what_it_builds_and_stops(self):
        text = source('vk_pipeline_serialization.cpp')
        self.assertEqual(text.count('g_warmup_gate.Stopped()'), 3)       # both pool jobs and the record reader
        for job in re.findall(r'warmup_pool->Push\(\[.*?\n        \}\);', text, re.S):
            self.assertLess(job.index('g_warmup_gate.Stopped()'), job.index('std::make_unique<'))   # before it is built
            self.assertIn('++g_warmup_filled;', job[:job.index('std::make_unique<')])      # an explained empty slot
        self.assertIn('pool->Queued() >= Warmup::SmallBatch', text)      # a batch at a time
        self.assertIn('Warmup::LogSmallMemory(num_pipelines, small_left)', text)
        memory = source('vk_warmup_memory.h')
        keep = memory[memory.index('bool Keep() {'):memory.index('bool Stopped() {')]
        # RAM5: the small warm-up keeps what it builds (a kept pipeline made from its shaders is the
        # cheap one) and stops at its line, which the presenter sets before it starts.
        self.assertIn('if (SmallWarmup()) {\n            return true;', keep)
        self.assertIn(': g_keep_line_mib.load();', memory)
        presenter = source('vk_presenter.cpp')
        self.assertLess(presenter.index('Warmup::SetKeepLine('), presenter.index('Warmup::StartSmallWarmup()'))
        self.assertIn('OWL note: Windows\' memory limit is tight', memory)

    def test_seed_reads_blocks_and_seeds_late(self):
        text = source('vk_warmup.cpp')
        self.assertIn('Warmup::ExtractShaders(GameFile(name), patch, shaders, &stats)', text)
        self.assertIn('GOW3_WARMUP_WHOLE_FILES', text)
        self.assertIn('Warmup::IsLateSeed(stamped, interrupted, false)', text)
        self.assertIn('if (!topup) {\n        write_text(state_path, stamp);', text)


if __name__ == '__main__':
    unittest.main()
