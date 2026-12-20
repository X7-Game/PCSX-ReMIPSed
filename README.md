PCSX-ReMIPSed
=============

PCSX-ReMIPSed is [PCSX-ReARMed](https://github.com/libretro/pcsx_rearmed)
with a MIPS-to-MIPS dynamic recompiler, made for
[X7 Game](https://github.com/MarsInsanity/X7Game) on the R36SX handheld
(MIPS 74Kc at 900 MHz, one core). It builds as its own libretro core,
`pcsx_remipsed_libretro.so`, next to the regular PCSX-ReARMed core rather
than in place of it. Everything apart from the recompiler and the MIPS
speed-ups below is ReARMed, so save states, rewind, achievements,
ReARMed's HLE BIOS and its per-game fixes all work as usual.

## What is different from PCSX-ReARMed

* **mipsrec**, a third dynarec next to ari64 and Lightrec
  (`libpcsxcore/mipsrec/`, `DYNAREC=mipsrec`). It is
  [PCSX4ALL](https://github.com/X7-Game/PCSX4ALL)'s MIPS recompiler
  (Ulrich Hecht's psx4all recompiler, reworked by Dmitry Smagin and
  Daniel Silsby), moved onto ReARMed's memory map and interfaces, with:
  * block linking: a block that ends in a jump or branch to a known
    address goes straight into the next block's code, without going back
    to the dispatch loop;
  * an assembly dispatch loop for the exits that still need it;
  * a fix for hardware register accesses whose base register the
    recompiler had not loaded yet (`lui rX; lw rX, off(rX)`): they could
    read the wrong register. PCSX4ALL has the fix too.
* **gpu_unai for the MIPS 74K** (`GPU_UNAI_MIPS74K=1`): 4-bit texture
  pages copied into a compact cache-friendly layout the first time they
  are used, texels fetched a few pixels ahead, fills with `PREF 30`,
  texture lighting with MIPS32r2 and DSP r2 instructions, and in hi-res
  downscaling mode only the lines that are shown get filled.
* **Frame conversion on MIPS** (`frontend/cspace.c`): two pixels per
  32-bit word and the next row prefetched, instead of what GCC makes of
  the generic vector code.
* **GTE**: on MIPS, the MAC1-3 dot products skip the per-step overflow
  checks when the inputs can't overflow. The results are the same.
* **`CD_READAHEAD_DEFAULT`**: a build option for the CD read-ahead default.
  On a single core the read-ahead thread only competes with the emulator,
  so X7 builds it with `0`.

On other CPUs the code built is the same as PCSX-ReARMed's. On MIPS, the
GTE and frame conversion changes apply to every build; the rest needs
`DYNAREC=mipsrec` and `GPU_UNAI_MIPS74K=1`.

## Speed on the R36SX

Frames per second, emulator only (nothing drawn), frames 600-6000 from
boot with the same scripted input, real BIOS. Both cores use the same core
options (below). ReMIPSed also has CD read-ahead off.

| Game | PCSX-ReARMed (Lightrec) | PCSX-ReMIPSed | |
|---|---|---|---|
| Bloody Roar | 45.1 | 72.9 | +62% |
| Bloody Roar II | 44.1 | 70.9 | +61% |
| CTR - Crash Team Racing | 68.7 | 103.1 | +50% |
| Crash Bandicoot: Warped | 65.7 | 97.2 | +48% |
| Street Fighter EX Plus Alpha | 56.5 | 85.9 | +52% |
| Tekken 3 | 54.2 | 71.6 | +32% |
| Wipeout 3 | 62.1 | 89.0 | +43% |

Against PCSX4ALL with the speed-ups X7 is working on (not released yet),
both drawing to the screen through X7's hardware scaling, from the same
saved scene. ReMIPSed ran in X7's RetroArch:

| Game | PCSX4ALL | PCSX-ReMIPSed | |
|---|---|---|---|
| Bloody Roar II * | 51.3 | 49.5 | -3.5% |
| Tekken 3 * | 58.9 | 57.1 | -3.1% |
| Wipeout 3 | 72.9 | 71.5 | -1.9% |

\* These pick a random stage and opponent, so the two scenes are similar,
not identical.

## Building

The recompiler needs a little-endian MIPS32r2 Linux target.
`GPU_UNAI_MIPS74K=1` also needs the DSP r2 ASE. Its fills assume 32-byte
cache lines, so leave it off on CPUs with longer lines.

    make -f Makefile.libretro platform=unix ARCH=mips \
        DYNAREC=mipsrec BUILTIN_GPU=unai GPU_UNAI_MIPS74K=1 \
        CD_READAHEAD_DEFAULT=0 CC=<cross gcc> CXX=<cross g++>

## Default core options

A `DYNAREC=mipsrec` build starts with PCSX4ALL's settings on slow MIPS
handhelds instead of PCSX-ReARMed's, so it needs no options file:

| Option | Default | PCSX-ReARMed's |
|---|---|---|
| `pcsx_rearmed_dithering` | `disabled` | `enabled` |
| `pcsx_rearmed_spu_reverb` | `disabled` | `enabled` |
| `pcsx_rearmed_spu_interpolation` | `off` | `simple` |
| `pcsx_rearmed_gpu_unai_fast_lighting` | `enabled` | `disabled` |
| `pcsx_rearmed_scale_hires` | `enabled` (480-line games drawn at 320x240) | `disabled` |
| `pcsx_rearmed_frameskip_type` | `auto` (a frame is skipped only when the sound buffer runs low: a game below full speed keeps its sound) | `disabled` |
| `pcsx_rearmed_frameskip_interval` | `1` (at most one frame skipped in a row: 128 ms of sound latency instead of 192, shorter freezes; Bloody Roar II's fights still run at full speed) | `3` |
| `pcsx_rearmed_psxclock` | `auto`, which is 50 here | `auto`, which is 57 |

Auto is PCSX4ALL's clock (cycle multiplier 2.0) instead of ReARMed's 1.75.
The per-game clock fixes in `libpcsxcore/database.c` still apply on Auto;
a fixed value turns them off. X7 also builds with `CD_READAHEAD_DEFAULT=0`
(`pcsx_rearmed_cd_readahead` = `0`): on a single-core CPU the read-ahead
thread only takes time from the emulator.

## Debug switches (environment variables)

| Variable | Effect |
|---|---|
| `MIPSREC_CHAIN=0` | no block linking (`1`: link, but never patch to direct jumps) |
| `MIPSREC_CHAIN_KINDS=n` | link only these exits: 1 J, 2 JAL, 4 BEQ/BNE, 8 others |
| `MIPSREC_LOOP=0` | dispatch every block from C instead of the assembly loop (no block linking either) |
| `MIPSREC_DUMP=lo,hi` | print the host code of blocks compiled in that PS1 address range |
| `MIPSREC_TRACE=1` | print the recompiler's state once per emulated second |
| `MIPSREC_MEM_LIMIT=kb` | a smaller code buffer, to test resets |

## How it was checked

* A CPU test program (about 6000 results: arithmetic, branches, load
  delays, hardware registers, exceptions) gives the same results with the
  recompiler as with ReARMed's interpreter, under qemu emulating the 74K.
* GPU test programs give the same VRAM as unmodified PCSX-ReARMed.
* Games were played by script from boot, comparing RAM and VRAM hashes
  between builds.

## Credits and license

* PCSX-ReARMed: notaz, the libretro team and everyone in `AUTHORS`.
* The MIPS recompiler: Ulrich Hecht (psx4all), Dmitry Smagin and Daniel
  Silsby (PCSX4ALL), with code by Nebuleon Fumika, Exophase and the PCSX
  team.
* gpu_unai: Unai and senquack.

The core as a whole is under the GNU GPL version 2 (`COPYING`), like
PCSX-ReARMed, whose files say "version 2 or any later version". The
recompiler's files keep their own notices: Ulrich Hecht's MIT-style
license (`recompiler.c` and the files it `#include`s, `mips_codegen.*`,
`mem_mapping.*` and others) or GPL version 2 or later (`host_asm.*`,
`mips_disasm.c`, `rec_loaddelay.h`). Both fit in a GPLv2 program.
PCSX4ALL's repository carries GPLv3 license text, but no code taken from
it is GPLv3-only.

---

PCSX-ReARMed - yet another PCSX fork
------------------------------------

![CI (Linux)](https://github.com/notaz/pcsx_rearmed/workflows/CI%20(Linux)/badge.svg)

PCSX ReARMed is yet another PCSX fork based on the PCSX-Reloaded project,
which itself contains code from PCSX, PCSX-df and PCSX-Revolution. This
version was originally ARM architecture oriented (hence the name) with
its MIPS->ARM dynamic recompilation and assembly optimizations, but more
recently it targets other architectures too. A fork of this emulator was
used in [PS Classic](https://en.wikipedia.org/wiki/PlayStation_Classic)
(without any coordination or even notification).

## Features
* ARM/ARM64 dynamic recompiler by Ari64
* [lightrec](https://github.com/pcercuei/lightrec/) dynamic recompiler for other architectures
* NEON GPU by Exophase for ARM NEON and x86 SSE2+
* PCSX4ALL GPU by Una-i/senquack for other architectures
* heavily modified P.E.Op.S. SPU
* BIOS HLE emulation (most games run without proprietary BIOS)
* libretro support

