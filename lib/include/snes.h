/**
 * @file snes.h
 * @brief OpenSNES common-case master header
 *
 * Pulls every module a typical project needs (console, video, sprite,
 * background, input, dma, text, interrupt, system, mode7, hdma, window,
 * colormath, mosaic, map, debug). **Specialty modules are opt-in** —
 * include them separately when your project actually uses them, to keep
 * compile times down and the dependency graph honest:
 *
 * - `<snes/audio.h>` — SPC700 audio driver
 * - `<snes/math.h>` — fixed-point math, LUTs
 * - `<snes/sram.h>` — battery-backed save RAM
 * - `<snes/collision.h>` — bounding-box collision
 * - `<snes/lzss.h>` — LZSS decompression to VRAM
 * - `<snes/string.h>` — memcpy, memset, strlen and four more
 * - `<snes/vramqueue.h>` — VRAM uploads noted during the frame, sent in VBlank
 * - `<snes/gameloop.h>` — gameloop framework opt-in
 * - `<snes/asset.h>` — typed background / tileset bundles
 * - `<snes/scene.h>` — push/pop scene stack
 * - `<snes/panel.h>` — 9-slice HUD / dialog boxes on a BG layer
 * - `<snes/dsp1.h>` — DSP-1 coprocessor 3D math (needs USE_DSP1 := 1)
 * - `<snes/tile.h>` — build 2/4/8bpp tiles from pixels at run time
 * - `<snes/anim.h>` — declarative animation player
 * - `<snes/fixed32.h>` — 16.16 fixed-point math
 * - `<snes/apu.h>` — raw APU access: upload and run your own SPC700 program
 * - `<snes/apustream.h>` — data to APU RAM by HDMA during the picture
 * - `<snes/snesmod.h>` — SNESMOD tracker music and sound effects
 * - `<snes/object.h>` — game object engine (contrib module)
 * - `<snes/profile.h>` — performance profiling
 * - `<snes/sa1.h>` — SA-1 coprocessor (needs USE_SA1 := 1)
 * - `<snes/superfx.h>` — Super FX (GSU) coprocessor (needs USE_SUPERFX := 1)
 *
 * The Doxygen list at the bottom of this header repeats the same split
 * for IDE / cross-reference tooling.
 *
 * @code
 * #include <snes.h>
 *
 * int main(void) {
 *     consoleInit();
 *     // Your game code here
 *     while (1) {
 *         WaitForVBlank();
 *     }
 * }
 * @endcode
 *
 * @author OpenSNES Team
 * @copyright MIT License
 */

#ifndef OPENSNES_H
#define OPENSNES_H

/*============================================================================
 * Version Information
 *============================================================================*/

/* The values below are kept in sync with `CHANGELOG.md` head and verified by
 * `devtools/check_doc_drift.py` at lint time (CI gate `lint.yml::doc-drift`).
 * When bumping the CHANGELOG for a release, bump these three macros in the
 * same commit — `.claude/rules/release.md` documents the step, and `make
 * lint-docs` fails fast on mismatch. */

/** @brief OpenSNES major version */
#define OPENSNES_VERSION_MAJOR 0

/** @brief OpenSNES minor version */
#define OPENSNES_VERSION_MINOR 56

/** @brief OpenSNES patch version */
#define OPENSNES_VERSION_PATCH 0

/** @brief OpenSNES version string */
#define OPENSNES_VERSION_STRING "0.56.0"

/*============================================================================
 * Core Headers
 *============================================================================*/

/* Standard types */
#include <snes/types.h>

/* Hardware registers */
#include <snes/registers.h>

/* Console initialization */
#include <snes/console.h>

/* Video / PPU */
#include <snes/video.h>

/* Sprites */
#include <snes/sprite.h>

/* Backgrounds */
#include <snes/background.h>

/* Input */
#include <snes/input.h>

/* DMA */
#include <snes/dma.h>

/* Text */
#include <snes/text.h>

/* Interrupts */
#include <snes/interrupt.h>

/* System variables (crt0.asm exports) */
#include <snes/system.h>

/* Mode 7 */
#include <snes/mode7.h>

/* HDMA */
#include <snes/hdma.h>

/* Window/Masking */
#include <snes/window.h>

/* Color Math */
#include <snes/colormath.h>

/* Mosaic Effects */
#include <snes/mosaic.h>

/* Map Engine */
#include <snes/map.h>

/* Debug Utilities */
#include <snes/debug.h>

/*============================================================================
 * Specialty modules — include separately, opt-in only
 *============================================================================
 *
 * These modules carry real linker / dependency cost when included, so the
 * master header keeps them out by default. Include the ones your project
 * actually uses, and add the matching name to LIB_MODULES in your example
 * Makefile (the transitive resolver in make/common.mk pulls deps for you).
 *
 *   #include <snes/audio.h>     // SPC700 audio driver
 *   #include <snes/math.h>      // fixed-point math, LUTs, hardware multiplier
 *   #include <snes/sram.h>      // battery-backed save RAM
 *   #include <snes/collision.h> // bounding-box collision
 *   #include <snes/lzss.h>      // LZSS decompression to VRAM
 *   #include <snes/string.h>    // memcpy, memmove, memset, strlen, strcmp, strcpy, strncpy
 *   #include <snes/vramqueue.h> // VRAM uploads noted during the frame, sent in VBlank
 *   #include <snes/gameloop.h>  // gameloop framework opt-in
 *   #include <snes/asset.h>     // typed BgAsset / GfxAsset bundles
 *   #include <snes/scene.h>     // push/pop scene stack
 *   #include <snes/tile.h>      // build 2/4/8bpp tiles from pixels at run time
 *   #include <snes/panel.h>     // 9-slice HUD / dialog boxes on a BG layer
 *   #include <snes/dsp1.h>      // DSP-1 3D math (needs USE_DSP1 := 1)
 *   #include <snes/anim.h>      // declarative animation player
 *   #include <snes/fixed32.h>   // 16.16 fixed-point math
 *   #include <snes/apu.h>       // raw APU access: your own SPC700 program
 *   #include <snes/apustream.h> // data to APU RAM by HDMA during the picture
 *   #include <snes/snesmod.h>   // SNESMOD tracker music and sound effects
 *   #include <snes/object.h>    // game object engine (contrib module)
 *   #include <snes/profile.h>   // performance profiling
 *   #include <snes/sa1.h>       // SA-1 coprocessor (needs USE_SA1 := 1)
 *   #include <snes/superfx.h>   // Super FX coprocessor (needs USE_SUPERFX := 1)
 */

#endif /* OPENSNES_H */
