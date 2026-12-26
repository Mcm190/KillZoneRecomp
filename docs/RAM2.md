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

## RAM4: a long chapter-2 run (merged tip 9b37588, 4K, pack Best, 7 min in the level)

Process memory by Windows category (tools/memmap.py), 300 s and 420 s in:

| category | committed | in RAM | what |
|---|---|---|---|
| Private | 21.6 GB | 10.9 GB | driver pipeline heaps (48-99 MiB regions, ~2.4 MiB per live pipeline), the game's host allocations, one fixed 512 MiB resident block |
| Mapped | 13.1 GB | 4.2 GB | guest pool 6.9 GB (0.7 GB resident), host-visible driver sections 2.9 + 1.7 GB (1.7 + 0.7 GB resident) |
| Image | 0.9 GB | 0.1 GB | exe and DLLs |

* Private RAM grows 8.1 -> 10.9 GB between 150 s and 420 s: pipelines the game needs that the preload
  did not keep are built from the driver cache and then stay (2.4 MiB each). The VMA/staging
  numbers are small by then (host staging ring released: 264 MiB; texture cache 3.4 GB is VRAM).
* Freed pipeline memory is reused by the driver (keep-none builds 14,000 pipelines and stays at 4.3 GB
  private), but it is never handed back to Windows: eviction can cap the growth, not shrink it.
* The only RAM cost of our own that is not driver or game data is the host staging prewarm (2 GiB zeroed
  pages at every loading screen). It was gated by free COMMIT only; it now also stops 3.5 GiB short of
  the free RAM (vk_host_memory.h PrewarmHostBytes). Same on a 32 GB PC; GOW3_STAGING_HOST_PREWARM_RAM=0
  restores the old behaviour. Not demonstrable on the 32 GB test PC (a ballast also eats the commit that
  the old gate checks, so the prewarm was skipped in both runs): proven by unit test only.
