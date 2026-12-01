/**
 * @file map.h
 * @brief Scrolling tilemap engine for Mode 1 backgrounds
 *
 * Provides hardware-efficient tilemap streaming using metatiles (8x8 pixel blocks).
 * Supports horizontal and vertical scrolling with incremental VRAM updates
 * during VBlank.
 *
 * ## Usage
 *
 * @code
 * #include <snes.h>
 * #include <snes/map.h>
 *
 * extern u8 maplevel, tilesetdef, tilesetatt;
 *
 * // Background tileset must be loaded at VRAM $2000 (tiles) and $6800 (tilemap)
 * bgInitTileSet(0, &tileset, &tilesetpal, 0, size, 16*2, BG_16COLORS, 0x2000);
 * bgSetMapPtr(0, 0x6800, SC_64x32);
 *
 * // Load map data (flushes VRAM internally — screen must be off)
 * mapLoad(&maplevel, &tilesetdef, &tilesetatt);
 *
 * setScreenOn();  // VRAM is ready
 *
 * // In main loop:
 * while (1) {
 *     mapUpdate();                   // Update scroll buffers
 *     mapUpdateCamera(playerx, playery);
 *     WaitForVBlank();
 *     mapVblank();                   // DMA updates to VRAM
 * }
 * @endcode
 *
 * @note Map engine uses VRAM address $6800 for the tilemap by default.
 *
 * ## Attribution
 *
 * Based on: PVSnesLib map engine by Alekmaul
 * Original: undisbeliever's castle_platformer
 * License: zlib (compatible with MIT)
 */

#ifndef OPENSNES_MAP_H
#define OPENSNES_MAP_H

#include <snes/types.h>

/*============================================================================
 * Tile Property Constants
 *============================================================================*/

/** @brief Empty tile (object will fall through) */
#define T_EMPTY     0x0000

/** @brief Solid tile (blocks movement) */
#define T_SOLID     0xFF00

/** @brief Ladder tile (object can climb) */
#define T_LADDER    0x0001

/** @brief Fire tile (object burns) */
#define T_FIRES     0x0002

/** @brief Spike tile (object dies) */
#define T_SPIKE     0x0004

/** @brief Platform tile (can jump through from below, land on top) */
#define T_PLATE     0x0008

/** @brief Slope 1x1 ascending right (floor rises left-to-right) */
#define T_SLOPEU1   0x0020

/** @brief Slope 1x1 descending right (floor drops left-to-right) */
#define T_SLOPED1   0x0021

/** @brief Slope 2x1 lower half ascending right */
#define T_SLOPELU2  0x0022

/** @brief Slope 2x1 lower half descending right */
#define T_SLOPELD2  0x0023

/** @brief Slope 2x1 upper half ascending right */
#define T_SLOPEUU2  0x0024

/** @brief Slope 2x1 upper half descending right */
#define T_SLOPEUD2  0x0025

/*============================================================================
 * Action Constants (used by both map and object engines)
 *============================================================================*/

#define ACT_STAND   0x0000  /**< Standing still */
#define ACT_WALK    0x0001  /**< Walking */
#define ACT_JUMP    0x0002  /**< Jumping */
#define ACT_FALL    0x0004  /**< Falling */
#define ACT_CLIMB   0x2000  /**< Climbing ladder (bit 13 — flag, combinable with state) */
#define ACT_DIE     0x4000  /**< Dying (bit 14 — flag, combinable with state) */
#define ACT_BURN    0x8000  /**< Burning (bit 15 — flag, combinable with state) */

/*============================================================================
 * Map Options
 *============================================================================*/

/** @brief Only allow scrolling to the right (no left scroll) */
#define MAP_OPT_1WAY   0x01

/** @brief Scroll BG2 instead of BG1 (VRAM address is still $6800) */
#define MAP_OPT_BG2    0x02

/*============================================================================
 * Exported Variables
 *============================================================================*/

/* The camera position is read with mapGetCameraX() / mapGetCameraY() (below).
 * Until 2026-10-03 it was two exported globals, `x_pos` and `y_pos`: names a
 * game is likely to want for itself, and that no alias could have moved
 * later. Replace `x_pos` by `mapGetCameraX()` and `y_pos` by
 * `mapGetCameraY()`; assembly code reads `map_cam_x` / `map_cam_y`. */

/* --- Bank $7E SLOT 2 (NOT C-accessible, ASM-only) --- */
/* The map engine's bulk data lives in Bank $7E:
 *   metatiles[4096]     — metatile definitions (4 tile entries per metatile)
 *   metatilesprop[2048] — tile collision properties
 *   bg_L1[2048]         — BG1 tilemap buffer
 *   mapadrrowlut[1024]  — row address lookup table
 * These are managed internally by mapLoad/mapUpdate/mapVblank.
 * C code accesses map data through mapGetMetaTile/mapGetMetaTilesProp.
 */

/*============================================================================
 * Functions
 *============================================================================*/

/**
 * @brief Load map data into the engine and flush to VRAM
 *
 * Initializes metatile definitions, tile properties, and the row lookup table.
 * Performs a full-screen tilemap refresh and DMAs it directly to VRAM.
 * After this call, the tilemap is ready — no separate mapVblank() needed
 * before setScreenOn().
 *
 * @param layer1map  Address of map data (format: u16 width, u16 height, u16 pad, then tile indices)
 * @param layertiles Address of the tile definitions: one 16-bit tilemap
 *                   entry per tile id of the map (opensnes-level's `.t16`),
 *                   up to 1024. The engine copies 4096 bytes from this
 *                   address whatever the file's size — a 126-byte `.t16` is
 *                   followed in memory by the bytes that follow it. Entries
 *                   past the last defined tile are therefore garbage; a
 *                   map must not reference them (opensnes-level never does).
 * @param tilesprop  Address of tile property data (collision types): one
 *                   16-bit word per tile id; 2048 bytes are copied, the
 *                   same way as @p layertiles.
 *
 * @note Must be called during forced blank (screen off). The function
 *       writes directly to VRAM via DMA.
 *
 * @note Data placement: the three blobs may live in any bank, ROM or RAM —
 * mapLoad and the scroll runtime honour each far pointer's bank byte. The
 * blobs opensnes-level writes are declared with ASSET_SECTION, which keeps
 * them out of bank $00; a map written by hand in assembly is declared the
 * same way. A blob built at run time may be in plain C RAM (below $2000),
 * in `FAR` RAM (bank $7E) or in bank $7F. The two tables are copied into
 * the engine's own RAM: from ROM by DMA, from RAM by the CPU (the console
 * cannot DMA from RAM into RAM), which costs about 54 master clocks a byte
 * against 8: both tables from RAM add some 280 000 master clocks, 0.8 of a
 * frame, to the load. A blob in plain C RAM is read through bank $7E (the
 * same bytes), so the fixed-size copy past the end of a short array, and
 * the engine's reads past the end of a short map, stay in RAM. The map
 * itself is not copied: it is read where it is for as long as the map is
 * shown, so a map in RAM must stay there, unchanged or changed on purpose.
 * C may read the blobs through a `const` pointer, which is
 * compiled as a far read; casting the `const` away is the one bank-blind
 * read (KNOWN_LIMITATIONS.md). To read the map at a position in pixels,
 * use mapGetMetaTile() and mapGetMetaTilesProp().
 */
void mapLoad(const u8 *layer1map, const u8 *layertiles, const u8 *tilesprop);

/**
 * @brief Update map scroll buffers based on camera position
 *
 * Call once per frame in the main loop. Builds horizontal/vertical
 * update buffers when the camera crosses tile boundaries.
 */
void mapUpdate(void);

/**
 * @brief Transfer map updates to VRAM
 *
 * Performs DMA transfers of scroll update buffers during VBlank.
 * Also updates BG scroll registers.
 *
 * @note Must be called during VBlank (after WaitForVBlank).
 */
void mapVblank(void);

/**
 * @brief Update camera position to follow an object
 *
 * Centers the camera on the given coordinates with boundary clamping.
 * Scroll trigger distances: X=128px from edges, Y=80px from edges.
 *
 * @param xpos X coordinate to focus on (in map pixels)
 * @param ypos Y coordinate to focus on (in map pixels)
 *
 * @note Pass the position of the object to FOLLOW (typically the player,
 * as in examples/maps/mapandobjects) — NOT a scroll/view origin. The view
 * centers itself on the point with edge clamping; feeding it a view origin
 * shifts the level by half a screen from where it was painted.
 */
void mapUpdateCamera(u16 xpos, u16 ypos);

/**
 * @brief Camera X position in pixels
 *
 * The left edge of the visible map, as mapUpdateCamera() last computed it.
 * Subtract it from a world X to get a screen X.
 *
 * @code
 * oamSet(0, player_x - mapGetCameraX(), player_y - mapGetCameraY(), ...);
 * @endcode
 *
 * @return Camera X, 0 to the map width minus 256
 */
u16 mapGetCameraX(void);

/**
 * @brief Camera Y position in pixels
 * @return Camera Y, 0 to the map height minus 224
 * @see mapGetCameraX
 */
u16 mapGetCameraY(void);

/**
 * @brief Get metatile index at map coordinates
 *
 * @param xpos X coordinate in map pixels
 * @param ypos Y coordinate in map pixels
 * @return Tile id: the low 10 bits of the map entry, 0 to 1023.
 */
u16 mapGetMetaTile(u16 xpos, u16 ypos);

/**
 * @brief Get tile collision property at map coordinates
 *
 * @param xpos X coordinate in map pixels
 * @param ypos Y coordinate in map pixels
 * @return Tile property value (T_EMPTY, T_SOLID, T_LADDER, etc.)
 */
u16 mapGetMetaTilesProp(u16 xpos, u16 ypos);

/**
 * @brief Set map engine options
 *
 * @warning Call it AFTER mapLoad(): mapLoad() clears the options (and zeroes
 *          the camera), so options set before it are lost
 *          without a trace.
 *
 * @param optmap Options bitmask (MAP_OPT_1WAY, MAP_OPT_BG2)
 */
void mapSetMapOptions(u8 optmap);

#endif /* OPENSNES_MAP_H */
