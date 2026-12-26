# RAM2 (2026-12-26): where the memory goes at 4K + pack "Best"

Test PC: 5800X3D, RTX 4090, 32 GB. Copy of the game, 4K output, pack Best selected, ~20 GB free before start.
Measured at the title screen after the preload (the chapter walk never reached a level in the copy, so
pack residency and gameplay hitches were NOT reproduced). Tools: tools/ram_ballast.py, tools/memmap.py.

| run | kept / total | private (commit) | working set | free RAM after |
|---|---|---|---|---|
| newrule (reserve 25%) | 4128-4577 / 13983 | 14.3-15.8 GB | 10.6-12.3 GB | 7.3-8.5 GB |
| 4000 MiB ballast | 2608 / 13983 | 11.1 GB | 8.1 GB | 7.7-8.0 GB |
| keepnone | 1 / 13983 | 4.3 GB | 2.4 GB | 13.9 GB |

* A kept pipeline costs ~2.4 MiB of commit and RAM (linear fit); base is ~4.8 GB.
* The guest pool (5632 MiB, pagefile-backed Mapped) is commit only: 0.5 GB resident.
* Our own per-program structs are ~26 KB. SPIR-V blobs in private memory: 3795 with ~4.5K kept
  pipelines vs 117 with none (small next to 9 GB). The growth is in many 48-255 MiB private regions,
  i.e. driver pipeline memory.
* Destroying every kept pipeline and shader module after the preload returned no commit or RAM to
  Windows (private 14935 -> 14935 MiB): the driver keeps its heap. Eviction or lazy rebuild of kept
  pipelines therefore cannot lower RAM on this driver; only not keeping them (the keep gate) does.

Conclusion: the gate in claude/14-warmup-lowmem is the real saving; no further lossless saving found
that is safe to ship.

## Follow-up (RAM3): the texture pack loads AFTER the preload

Gameplay mimic (RTX 4090 test PC, copy of the game, 4K, pack "Best", chapter 1:0, no ballast), merged
tip 39a43e2: 4,800 of 13,986 pipelines kept (about 8.7 GB free after the preload); then the pack grew to
about 5.2 GB resident and free RAM fell to 1.5 GB (593 MB at the lowest sample); 555 compile waits,
4.0 s in all, worst 136 ms; the "RAM is tight" note fired. Report 231799 matches.

Rule now: with a pack selected, the preload's RAM reserve is the usual quarter of the RAM (2500..8192
MiB) PLUS the pack's expected residency (`PackExpectedRamMiB`: index entries x 286 KiB, at most 6 GiB;
"Best" = 18,629 entries = 5,203 MiB), never more than 5/8 of the RAM. 32 GB PC with "Best": 13,168 MiB
stay free (was 7,965). No pack selected: unchanged. GOW3_WARMUP_RAM_RESERVE_MB still overrides. The
pack's own gate (stop under 2,560 MiB free, resume above 3,584) is unchanged: it already reacts to the
real free RAM while the pack loads.
