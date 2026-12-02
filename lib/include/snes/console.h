/**
 * @file console.h
 * @brief SNES Console Initialization and Core Functions
 *
 * Provides functions for initializing SNES hardware and core functionality
 * like VBlank synchronization.
 *
 * ## Basic Usage
 *
 * @code
 * #include <snes.h>
 *
 * int main(void) {
 *     // Initialize hardware
 *     consoleInit();
 *
 *     // Set up your game...
 *
 *     // Main game loop
 *     while (1) {
 *         // Wait for VBlank (required for stable graphics)
 *         WaitForVBlank();
 *
 *         // Update game logic
 *         // Handle input
 *         // Update sprites/backgrounds
 *     }
 * }
 * @endcode
 *
 * ## Attribution
 *
 * Originally from: PVSnesLib (https://github.com/alekmaul/pvsneslib)
 * Author: Alekmaul
 * License: zlib (compatible with MIT)
 * Modifications:
 *   - Renamed functions for clarity
 *   - Added comprehensive documentation
 *
 * @author OpenSNES Team
 * @copyright MIT License
 */

#ifndef OPENSNES_CONSOLE_H
#define OPENSNES_CONSOLE_H

#include <snes/types.h>
#include <snes/registers.h>  /* REG_INIDISP for inline setScreenOn/Off bodies */

/* Removed on 2026-10-05 (1.0 plan, lot C): consoleInitEx, getRegion, rand, srand.
 * The replacements are in docs/UPGRADING.md; `make check-upgrade` names them. */

/*============================================================================
 * Initialization
 *============================================================================*/

/**
 * @brief Initialize SNES hardware
 *
 * Must be called at the start of your program. What it does, exactly:
 * - forces blank, brightness shadow = 15
 * - detects PAL / NTSC
 * - seeds rngNext() from the H/V counters
 * - BG mode 1, BG1 tilemap at VRAM $0400 (32x32), BG1 tiles at $0000
 * - mosaic off, all 256 CGRAM entries cleared to black
 * - enables NMI + auto-joypad, and DROPS any armed H/V timer IRQ bits
 *
 * It does not clear work RAM or set up the CPU (crt0 did that before main),
 * and it loads no palette — this list claimed all three until 2026-09-20.
 *
 * After calling, screen is blanked (black). Call setScreenOn() to enable
 * display after you've set up your graphics.
 *
 * @code
 * int main(void) {
 *     consoleInit();
 *
 *     // Load graphics...
 *     // Set up sprites...
 *
 *     setScreenOn();  // Now show the screen
 *
 *     while (1) {
 *         WaitForVBlank();
 *     }
 * }
 * @endcode
 */
void consoleInit(void);

/**
 * @brief Put every PPU register, and the library's PPU shadows, back to
 *        their power-on state
 *
 * crt0 writes all the PPU registers once, at boot; consoleInit() rewrites
 * only a few of them. A screen set up after another one therefore inherits
 * whatever the first left: sprite size and tile base (OBJSEL), BG2-4 maps
 * and tiles, scrolls, main and sub screen (TM/TS), windows, color math,
 * mosaic, the BG mode, Mode 7's matrix, a running HDMA. ppuReset() undoes
 * all of it, in this order:
 * - HDMA stopped (HDMAEN = 0, the HDMA module's state cleared);
 * - every write-only PPU register from $2100 to $2133 set to the value crt0
 *   writes at boot: forced blank, BGMODE 0, all map and tile bases 0,
 *   horizontal scrolls 0 and vertical scrolls -1 (tilemap row 0 on the
 *   first line), the identity Mode 7 matrix, windows and color math off,
 *   TM = BG1, TS = 0, fixed colour black, SETINI 0;
 * - the shadows of the console, background, mosaic, color math, window,
 *   Mode 7 and HDMA modules set to their value at main(): brightness 15,
 *   screen marked blanked, a running fadeStart() stopped, scrolls 0;
 * - oamClear(): every sprite hidden, uploaded at the next WaitForVBlank().
 *
 * After it the screen is black (forced blank) and the next screen is set up
 * as after consoleInit(): mode, palettes, tiles, maps, setScreenOn().
 *
 * @par When to call it
 * Between two screens, before the setup of the next one: leaving the title
 * for the game, the game for its game-over screen, a level for the next
 * when the next uses another layout. Call it from the main loop, never from
 * an NMI callback: the screen is blanked the moment it starts.
 *
 * @par Module and cost
 * Module `ppu_reset` (add it to `LIB_MODULES`; it brings console, background,
 * colormath, mosaic, window, mode7, hdma and sprite with it). It costs 283
 * bytes of ROM (a 140-byte register table and its loop), at most 31 bytes
 * of RAM (the shadows of those modules, for a ROM that did not link them
 * already), and 167,832 master cycles a call on luna, under half a frame, of
 * which 145,816 are oamClear() (examples/basics/ppu_reset). A ROM that lists
 * the module and never calls ppuReset() is byte for byte the ROM that does
 * not list it.
 *
 * @warning It does not touch the contents of VRAM, CGRAM or OAM (only their
 *          address registers; the OAM buffer is cleared and uploaded by the
 *          next NMI as usual), the audio (SPC700), NMITIMEN (NMI, joypad and
 *          IRQ settings stay), an NMI callback set with nmiSet(), the text
 *          module's buffer, the VRAM queue, nor the dynamic sprite engine's
 *          state: reinitialise those that the next screen uses with their own
 *          init function (textInit(), oamDynamicInit(), ...).
 * @warning The BG mode after it is 0, not consoleInit()'s Mode 1: call
 *          setMode() in the next screen's setup.
 */
void ppuReset(void);

/*============================================================================
 * Screen Control
 *============================================================================*/

/**
 * @brief Enable screen display
 *
 * Turns on the display after initialization or a screen blank, at the LAST
 * brightness set (15 after consoleInit). After fadeOut() that level is 0, so
 * the screen stays black until fadeIn() or setBrightness() — which is what
 * the fade example below relies on. (Documented as "full brightness" until
 * 2026-09-20.)
 *
 * @code
 * consoleInit();
 * // ... load graphics ...
 * setScreenOn();  // Display is now visible
 * @endcode
 */
void setScreenOn(void);

/**
 * @brief Disable screen display (blank)
 *
 * Turns off the display. Use during major VRAM updates that
 * can't complete during VBlank.
 *
 * @code
 * setScreenOff();
 * // ... massive VRAM update ...
 * setScreenOn();
 * @endcode
 */
void setScreenOff(void);

/**
 * @brief Set screen brightness
 *
 * @param brightness Brightness level (0-15, 0=black, 15=full)
 *
 * @warning `setBrightness(0)` is NOT forced blank. It makes the screen
 *          black, but the PPU keeps fetching, so **VRAM and CGRAM
 *          writes are still rejected**. Only setScreenOff() (INIDISP
 *          bit 7) opens the write window outside VBlank.
 *
 *          The mistake survives testing: a small transfer written this
 *          way lands inside VBlank and is correct every time, while a
 *          multi-KB one has its tail dropped during active display. Use
 *          setScreenOff() / setScreenOn() around any upload that is not
 *          comfortably inside the VBlank budget — see dmaCopyVram().
 *
 * @warning The register is written at the call, not at the next VBlank. A
 *          call made while the screen is being drawn changes the lines
 *          still to come, and that frame shows two levels. Call it just
 *          after WaitForVBlank(). The same holds for the first level that
 *          fadeOut(), fadeIn() and fadeStart() set, and for every level
 *          fadeStep() writes: call WaitForVBlank() before them.
 *
 * @code
 * // Fade in effect
 * for (u8 i = 0; i <= 15; i++) {
 *     setBrightness(i);
 *     WaitForVBlank();
 * }
 * @endcode
 */
void setBrightness(u8 brightness);

/**
 * @brief Fade the screen from full brightness (15) down to black (0).
 *
 * Steps INIDISP brightness from 15 → 0, waiting @p speed VBlank frames
 * between each step. Final state: `setBrightness(0)` (visually black,
 * screen still rendering). Combine with `setScreenOff()` afterwards if
 * you want to also enter force-blank for safe VRAM updates.
 *
 * At 60 fps (NTSC):
 * - `speed=1` → 16 frames (~0.27 s, fast/snappy)
 * - `speed=3` → 48 frames (~0.80 s, cinematic)
 * - `speed=6` → 96 frames (~1.60 s, dramatic)
 *
 * @param speed VBlank frames to wait between each brightness step.
 *              `speed=0` waits for nothing: all 16 steps are written in one
 *              burst, i.e. an instant cut, not a fade.
 *
 * @note Under forced blank the brightness writes are skipped (the shadow
 *       still moves), so a fade does nothing visible until setScreenOn().
 *
 * @code
 * fadeOut(3);              // ~0.8 s cinematic fade
 * setScreenOff();          // force-blank for VRAM swap
 * dmaCopyVram(new_tiles, 0, ...);
 * setScreenOn();
 * fadeIn(3);
 * @endcode
 */
void fadeOut(u8 speed);

/**
 * @brief Fade the screen from black (0) up to full brightness (15).
 *
 * Symmetric counterpart to @ref fadeOut. Steps INIDISP brightness from
 * 0 → 15, waiting @p speed VBlank frames between each step.
 *
 * @param speed VBlank frames to wait between steps (see @ref fadeOut for
 *              the wall-clock cost at common values).
 */
void fadeIn(u8 speed);

/** @brief fadeStart() direction: from full brightness down to black */
#define FADE_OUT 0
/** @brief fadeStart() direction: from black up to full brightness */
#define FADE_IN  1

/**
 * @brief Start a fade that does not hold the program: the frames are yours
 *
 * fadeOut() and fadeIn() wait `16 x speed` frames inside the call, and
 * nothing else runs meanwhile: no sound driver, no animation, no input. This
 * does the same fade a step per frame, so the main loop keeps going:
 *
 * @code
 * fadeStart(FADE_OUT, 3);
 * do {
 *     WaitForVBlank();
 *     soundUpdate();           // whatever the loop does each frame
 * } while (fadeStep());
 * @endcode
 *
 * It writes the first level (15 for FADE_OUT, 0 for FADE_IN) and returns;
 * @ref fadeStep makes each of the 15 others. The fade lasts as long as
 * the blocking one: `16 x speed` frames, so `fadeStep()` returns 0 on the
 * call that comes `16 x speed` frames after `fadeStart()`.
 * `speed` 0 writes the end level at once, and `fadeStep()` returns 0. One
 * fade runs at a time: a new `fadeStart()` replaces the one under way. Under
 * forced blank the brightness writes are skipped, as for @ref fadeOut.
 *
 * @param direction FADE_OUT or FADE_IN
 * @param speed     VBlank frames between two levels
 */
void fadeStart(u8 direction, u8 speed);

/**
 * @brief Advance the fade started by fadeStart(), one call a frame
 *
 * Call it once per frame, after WaitForVBlank(). It counts the frames of
 * the wait between two levels and writes the next level when they are
 * over.
 *
 * @return 1 while the fade runs (the call that writes the last level
 *         included), 0 once it is over, or when none was started
 */
u8 fadeStep(void);

/**
 * @brief Is a fade started by fadeStart() still running?
 * @return 1 until the call of fadeStep() that returns 0, then 0
 */
u8 fadeRunning(void);

/**
 * @brief Get current brightness
 *
 * @return Current brightness level (0-15)
 */
u8 getBrightness(void);

/*============================================================================
 * VBlank Synchronization
 *============================================================================*/

/**
 * @brief Wait for next VBlank period
 *
 * Blocks until the PPU enters Vertical Blank. This is essential for:
 * - Stable graphics (prevents tearing)
 * - Safe VRAM/OAM/CGRAM updates
 * - Consistent game timing
 *
 * Call once per frame in your main loop.
 *
 * The capital W is deliberate: the name is PVSnesLib's, kept so a port needs
 * no edit. It is the only function of the library not in camelCase.
 *
 * @code
 * while (1) {
 *     // Update game logic (can happen during active display)
 *     updatePlayer();
 *     checkCollisions();
 *
 *     // Wait for VBlank
 *     WaitForVBlank();
 *
 *     // Now safe to update graphics
 *     updateOAM();
 *     scrollBackground();
 * }
 * @endcode
 *
 * @note VBlank occurs ~60 times/second (NTSC) or ~50 times/second (PAL)
 * @note On return the NMI handler has ALREADY run: the OAM upload, the text
 *       tilemap flush, the scroll sync, your nmiSet() callback and the
 *       auto-joypad wait have used part of VBlank. What is left is safe for
 *       VRAM / CGRAM writes, but it is not the whole VBlank.
 * @warning Hangs forever if NMI is disabled (NMITIMEN bit 7 clear): it sleeps
 *          until the NMI handler clears the handshake flag.
 */
void WaitForVBlank(void);

/**
 * @brief Check if currently in VBlank
 *
 * @return 1 if in VBlank, 0 in active display (0xFF for "yes" until
 *         2026-09-22)
 */
u8 isInVBlank(void);

/*============================================================================
 * Frame Counter
 *============================================================================*/

/**
 * @brief Get frame counter
 *
 * Returns the number of VBlanks since initialization.
 * Wraps at 65535.
 *
 * Inlined for zero-call-overhead access (just a 16-bit load).
 *
 * @return Frame count
 *
 * @code
 * // Simple animation timing
 * u8 anim_frame = (getFrameCount() / 8) % 4;
 * @endcode
 */
inline u16 getFrameCount(void) {
    extern volatile u16 frame_count;
    return frame_count;
}

/**
 * @brief Reset frame counter
 *
 * Sets frame counter to 0. Useful for timing game events.
 */
void resetFrameCount(void);

/*============================================================================
 * System Information
 *============================================================================*/

/**
 * @brief Check if PAL system
 *
 * @return 1 if PAL (50Hz), 0 if NTSC (60Hz) (it returned 0xFF for PAL
 *         before 2026-09-22)
 *
 * Safe to call at any time, including before consoleInit(): the first call
 * reads the region from $213F itself (it used to return 0 until
 * consoleInit() had run).
 *
 * @code
 * if (isPAL()) {
 *     // Adjust game speed for 50Hz
 * }
 * @endcode
 */
u8 isPAL(void);

/*============================================================================
 * Random Number Generation
 *============================================================================*/

/**
 * @brief Next pseudo-random 16-bit number
 *
 * A 16-bit linear feedback shift register (x^16 + x^14 + x^13 + x^11 + 1).
 * Named rand() until 2026-09-22 (that name was removed on 2026-10-05) — a libc name for a function that is not the
 * libc one (no RAND_MAX, 1-65535, a u16), which collides the day any C
 * library code is linked.
 *
 * @return Random value 1-65535 — a 16-bit LFSR never yields 0 (and a zero
 *         seed is replaced, see rngSeed())
 *
 * @code
 * u16 enemy_x = rngNext() % 256;
 * @endcode
 */
u16 rngNext(void);

/**
 * @brief Seed the generator (the srand() of 0.x, removed 2026-10-05)
 *
 * consoleInit() seeds it from the H/V counters; reseed from a player action
 * (`rngSeed(getFrameCount())` on START) for a different game each run.
 *
 * @param seed Initial seed value; 0 is replaced by a fixed non-zero state
 */
void rngSeed(u16 seed);

#endif /* OPENSNES_CONSOLE_H */
