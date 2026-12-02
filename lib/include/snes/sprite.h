/**
 * @file sprite.h
 * @brief SNES Sprite (Object) Management
 *
 * Functions for managing hardware sprites (OBJ).
 *
 * ## SNES Sprite Limits
 *
 * - 128 sprites total
 * - 32 sprites per scanline
 * - Sizes: 8x8, 16x16, 32x32, 64x64
 * - 8 palettes (16 colors each, sharing color 0)
 *
 * ## Usage
 *
 * @code
 * // Initialize sprite system (defaults: 8x8/16x16 sprites, tile base 0)
 * oamInit(OAM_DEFAULT_SIZE, OAM_DEFAULT_TILE_BASE);
 *
 * // Set up a sprite
 * oamSet(0, 100, 80, 0, 0, 0, 0);  // Sprite 0 at (100, 80)
 *
 * // In main loop
 * WaitForVBlank();
 * oamUpdate();  // Copy OAM buffer to hardware
 * @endcode
 *
 * @author OpenSNES Team
 * @copyright MIT License
 *
 * ## Attribution
 *
 * Based on: PVSnesLib sprite system by Alekmaul
 */

#ifndef OPENSNES_SPRITE_H
#define OPENSNES_SPRITE_H

#include <snes/types.h>

/* Removed on 2026-10-05 (1.0 plan, lot C): oamDrawMeta, oamDrawMetaFlip.
 * The replacements are in docs/UPGRADING.md; `make check-upgrade` names them. */

/*============================================================================
 * Constants
 *============================================================================*/

/** @brief Maximum number of hardware sprites */
#define MAX_SPRITES 128

/** @brief Sprite size indices (for oamInit, oamInitGfxSet) */
#define OBJ_SIZE8_L16   0   /**< Small=8x8, Large=16x16 */
#define OBJ_SIZE8_L32   1   /**< Small=8x8, Large=32x32 */
#define OBJ_SIZE8_L64   2   /**< Small=8x8, Large=64x64 */
#define OBJ_SIZE16_L32  3   /**< Small=16x16, Large=32x32 */
#define OBJ_SIZE16_L64  4   /**< Small=16x16, Large=64x64 */
#define OBJ_SIZE32_L64  5   /**< Small=32x32, Large=64x64 */

/** @brief Macro to convert size index to OBJSEL register value */
#define OBJ_SIZE_TO_REG(size) ((size) << 5)

/** @brief Convert VRAM word address to OBJSEL name base bits (0-2) */
#define OBJ_BASE(vram_addr) (((vram_addr) >> 13) & 0x07)

/**
 * @brief Build OBJSEL register value from size constant + VRAM base address
 * @param size One of OBJ_SIZE8_L16 .. OBJ_SIZE32_L64
 * @param vram_addr VRAM word address for sprite tiles (must be 8KB-aligned)
 *
 * @code
 * REG_OBJSEL = OBJSEL(OBJ_SIZE16_L32, 0x4000);  // = 0x62
 * REG_OBJSEL = OBJSEL(OBJ_SIZE8_L16,  0x4000);  // = 0x02
 * @endcode
 */
#define OBJSEL(size, vram_addr) ((u8)(OBJ_SIZE_TO_REG(size) | OBJ_BASE(vram_addr)))

/** @brief CGRAM base offset for sprite palettes (sprites use colors 128-255) */
#define OBJ_CGRAM_BASE  128

/** @brief CGRAM color index for sprite palette n (0-7) */
#define OBJ_CGRAM_PAL(n)  (OBJ_CGRAM_BASE + (n) * 16)

/** @brief Size of one 16-color palette in bytes (16 colors x 2 bytes per BGR555) */
#define PALETTE_16_SIZE  32

/** @brief Y coordinate that hides a sprite below the NTSC visible area */
#define OAM_Y_OFFSCREEN  0xE0

/** @brief OAM extension table offset in bytes (starts after 128*4 main entries) */
#define OAM_EXT_OFFSET  512

/** @brief OAM extension table size in bytes (2 bits per sprite, 128 sprites) */
#define OAM_EXT_SIZE    32

/** @brief Total OAM buffer size in bytes (512 main + 32 extension) */
#define OAM_BUFFER_SIZE 544

/** @brief Y position to hide sprite */
#define OBJ_HIDE_Y  240

/** @brief Sprite size selection */
#define OBJ_SMALL   0   /**< Use small sprite size */
#define OBJ_LARGE   1   /**< Use large sprite size */

/*============================================================================
 * Dynamic Sprite Engine Constants
 *============================================================================*/

/** @brief Sprite type identifiers for dynamic engine */
#define OBJ_SPRITE32    1   /**< 32x32 sprite identifier */
#define OBJ_SPRITE16    2   /**< 16x16 sprite identifier */
#define OBJ_SPRITE8     4   /**< 8x8 sprite identifier */

/** @brief Maximum sprites in VRAM upload queue */
#define OBJ_QUEUELIST_SIZE  128

/** @brief Unused: the engine's NMI hook sent seven entries (7 * 6 bytes) per
 *  VBlank; it now sends what fits its byte budget, see
 *  oamDynamicSetVBlankBudget(). Kept so that code naming it still builds. */
#define MAXSPRTRF   (7 * 6)

/** @brief 32x32 dynamic sprites drawn in one frame at most (the slots of the
 *  engine's tables, VRAM $0000-$0FFF); a draw past them is refused */
#define OAM_DYNAMIC_SLOTS_32    16
/** @brief 16x16 dynamic sprites drawn in one frame at most */
#define OAM_DYNAMIC_SLOTS_16    64
/** @brief 8x8 dynamic sprites drawn in one frame at most */
#define OAM_DYNAMIC_SLOTS_8     128

/**
 * @brief What one queued frame costs the engine's NMI hook, in bytes
 *
 * The unit of vramQueueCost() (one byte is 8 master cycles of DMA): the tile
 * bytes plus the hook's own time for the frame and each of its DMA rows,
 * measured on luna (SlowROM: 7 276, 2 648 and 1 344 master cycles). The
 * hook sends a frame only if its cost fits what is left of the VBlank budget.
 */
#define OAM_DYNAMIC_COST_32     910
/** @brief Cost of a queued 16x16 frame (see OAM_DYNAMIC_COST_32) */
#define OAM_DYNAMIC_COST_16     331
/** @brief Cost of a queued 8x8 frame (see OAM_DYNAMIC_COST_32) */
#define OAM_DYNAMIC_COST_8      168

/**
 * @brief Default VBlank budget of the engine's NMI hook on NTSC, in bytes
 *
 * Four 32x32 frames (4 * OAM_DYNAMIC_COST_32), or eleven 16x16, or twenty-one
 * 8x8. A frame in which sprites drawn the frame before are not drawn again
 * spends about 100 bytes of it per such sprite: the NMI hides them first.
 * oamDynamicInit() sets it, or OAM_DYNAMIC_BUDGET_PAL on a PAL console.
 */
#define OAM_DYNAMIC_BUDGET_NTSC 3640
/** @brief Default budget on PAL: the NTSC one plus the 50 lines PAL's blank
 *  has more (165 bytes a line), so that the same time is left after the hook */
#define OAM_DYNAMIC_BUDGET_PAL  11890
/** @brief What overscan takes off the budget at each VBlank: the 15 lines
 *  (165 bytes each) its blank lacks, starting at line 240 instead of 225.
 *  The NMI hook loads the budget less this, never below
 *  OAM_DYNAMIC_COST_32, while videoSetOverscan(1) is on; the budget itself
 *  (oam_dynamic_budget) is not changed. */
#define OAM_DYNAMIC_BUDGET_OVERSCAN 2475

/*============================================================================
 * Dynamic Sprite Structure
 *============================================================================*/

/**
 * @brief Dynamic sprite state structure (16 bytes, PVSnesLib compatible)
 *
 * Used by the dynamic sprite engine to track per-sprite state including
 * position, animation frame, and graphics pointer for VRAM uploads.
 *
 * @code
 * // Set up sprite 0
 * oambuffer[0].oamx = 100;
 * oambuffer[0].oamy = 80;
 * oambuffer[0].oamframeid = 0;
 * oambuffer[0].oamattribute = OBJ_PRIO(2) | OBJ_PAL(0);
 * oambuffer[0].oamrefresh = 1;  // Request VRAM upload
 * OAM_SET_GFX(0, sprite_tiles);  // Set 24-bit graphics address
 *
 * // In game loop
 * oamDynamicDraw(0);  // Draw + queue VRAM upload (NMI auto-flushes)
 * @endcode
 */
typedef struct {
    s16 oamx;           /**< 0-1: X position on screen */
    s16 oamy;           /**< 2-3: Y position on screen */
    u16 oamframeid;     /**< 4-5: Frame index in sprite sheet */
    u8 oamattribute;    /**< 6: Attributes (vhoopppc) - flip, priority, palette, tile high bit */
    u8 oamrefresh;      /**< 7: Set to 1 to request VRAM upload of graphics */
    u16 oamgfxaddr;     /**< 8-9: Low 16-bit address of graphics data */
    u8 oamgfxbank;      /**< 10: Bank byte of graphics address */
    u8 _pad;            /**< 11: Padding byte */
    u16 _reserved1;     /**< 12-13: Padding for 16-byte alignment */
    u16 _reserved2;     /**< 14-15: Padding for 16-byte alignment */
} t_sprites;

/*============================================================================
 * Compile-time struct layout assertions
 * Must match the oambuffer layout in sprite_dynamic.asm exactly.
 *============================================================================*/

_Static_assert(sizeof(t_sprites) == 16, "t_sprites must be 16 bytes");
_Static_assert(__builtin_offsetof(t_sprites, oamx) == 0, "oamx offset mismatch");
_Static_assert(__builtin_offsetof(t_sprites, oamy) == 2, "oamy offset mismatch");
_Static_assert(__builtin_offsetof(t_sprites, oamframeid) == 4, "oamframeid offset mismatch");
_Static_assert(__builtin_offsetof(t_sprites, oamattribute) == 6, "oamattribute offset mismatch");
_Static_assert(__builtin_offsetof(t_sprites, oamrefresh) == 7, "oamrefresh offset mismatch");
_Static_assert(__builtin_offsetof(t_sprites, oamgfxaddr) == 8, "oamgfxaddr offset mismatch");
_Static_assert(__builtin_offsetof(t_sprites, oamgfxbank) == 10, "oamgfxbank offset mismatch");

/**
 * @brief Set sprite graphics address — any bank
 *
 * Stores the address AND the bank byte of @p gfx: a C pointer is a far
 * pointer, so the macro reads the bank from it. Until 2026-09-20 it wrote
 * bank 0 (a pre-A6 leftover: "cc65816 passes 16-bit pointers"), which only
 * worked while the linker happened to put the tiles in bank $00 — and read
 * the wrong bank, silently, for tiles declared with ASSET_SECTION.
 *
 * @param id Sprite index (0-127)
 * @param gfx Pointer to graphics data (any bank)
 */
#define OAM_SET_GFX(id, gfx) do { \
    oambuffer[id].oamgfxaddr = (u16)(u32)(const void *)(gfx); \
    oambuffer[id].oamgfxbank = (u8)((u32)(const void *)(gfx) >> 16); \
} while(0)

/* OAM_SET_GFX_BANK(id, gfx, bank) was removed on 2026-10-05: OAM_SET_GFX() reads
 * the bank from its pointer (docs/UPGRADING.md). */

/* --- Bank $00 SLOT 1 (C-accessible, < $2000) --- */

/**
 * @brief Dynamic sprite buffer (128 entries, 2048 bytes)
 *
 * Game-level sprite state for the dynamic sprite engine.
 * Each entry tracks a sprite's position, animation frame, and graphics pointer.
 * Separate from oamMemory (hardware OAM buffer at $0300-$051F).
 */
extern t_sprites oambuffer[128];

/*============================================================================
 * Initialization
 *============================================================================*/

/**
 * @brief Default sprite size mode — small=8×8 / large=16×16.
 *
 * Same value as OBJ_SIZE8_L16 (the most common configuration: 8×8 tiles
 * for HUD elements and 16×16 for characters/projectiles).
 */
#define OAM_DEFAULT_SIZE        OBJ_SIZE8_L16
/** @brief Default sprite tile base — 0 = tiles at VRAM word $0000. */
#define OAM_DEFAULT_TILE_BASE   0

/**
 * @brief Initialize the sprite (OAM) system.
 *
 * Sets the OBJSEL register (sprite size mode + tile base) and clears the
 * OAM shadow buffer so all sprites start hidden. Must be called before
 * any other oam* function. Replaces the v1 oamInit/oamInitEx pair —
 * pass OAM_DEFAULT_* constants for the previous oamInit(void) defaults.
 *
 * @param size       Sprite size mode (OBJ_SIZE_*; use OAM_DEFAULT_SIZE for
 *                   the standard 8×8/16×16 layout)
 * @param name_base  OBJ name base, a PAGE NUMBER 0-7 — **not** a VRAM
 *                   address. Each page is $2000 WORD addresses (16 KB),
 *                   so tiles DMA'd to word $4000 need base 2. Prefer
 *                   OBJ_NAME_BASE(addr) over computing it by hand; use
 *                   OAM_DEFAULT_TILE_BASE for tiles at VRAM $0000.
 *
 * @warning The value is masked to 3 bits. Passing a VRAM address — the
 *          natural mistake, since every other VRAM parameter in the SDK
 *          takes one — silently yields a wrong base: `0x6000 & 7` is 0,
 *          and the sprites render whatever tiles sit at word 0. There is
 *          no diagnostic; the symptom is a sprite drawn as background
 *          garbage. The doc also once claimed $1000-word steps, which
 *          made fix32_orbit's sprite read blank VRAM (#115).
 */
void oamInit(u16 size, u16 name_base);

/**
 * @brief Convert a VRAM **word** address into an OBJ name base (0-7).
 *
 * OBJSEL stores the sprite tile area as a 3-bit *page number*, not an
 * address: page N means word address `N << 13`. Passing a VRAM address
 * to oamInit() directly is therefore wrong — it is masked to 3 bits, so
 * `0x6000` becomes base 0 and the sprites render whatever tiles happen
 * to live at word 0 (usually the background's). Nothing reports it.
 *
 * Use this macro and the intent survives the call:
 * @code
 * oamInit(OBJ_SIZE8_L16, OBJ_NAME_BASE(0x6000));   // base 3
 * @endcode
 *
 * @param vram_word_addr VRAM word address, a multiple of $2000
 */
#define OBJ_NAME_BASE(vram_word_addr) (((vram_word_addr) >> 13) & 0x07)

/**
 * @brief Initialize sprite graphics and palette (PVSnesLib compatible)
 *
 * Loads sprite tiles to VRAM and palette to CGRAM, and configures
 * the sprite tile base address and sizes.
 *
 * @param tileSource Address of sprite tile graphics
 * @param tileSize Size of tile data in bytes
 * @param tilePalette Address of sprite palette data
 * @param paletteSize Size of palette data in bytes
 * @param paletteEntry Palette number (0-7, placed at color 128+entry*16)
 * @param vramAddr VRAM address for tiles (must be 8KB aligned)
 * @param oamSize Sprite size configuration (OBJ_SIZE_*)
 *
 * @code
 * extern char sprite_tiles[], sprite_tiles_end[];
 * extern char sprite_pal[];
 * oamInitGfxSet(sprite_tiles, sprite_tiles_end - sprite_tiles,
 *               sprite_pal, 32, 0, 0x6000, OBJ_SIZE16_L32);
 * @endcode
 */
void oamInitGfxSet(const u8 *tileSource, u16 tileSize, const u8 *tilePalette,
                   u16 paletteSize, u8 paletteEntry, u16 vramAddr, u8 oamSize);

/*============================================================================
 * Sprite Properties
 *============================================================================*/

/* Sprite ids are u16 in every function below. The setters other than oamSet()
 * took a u8 until 2026-09-21: an id of 256 was truncated to 0 BEFORE the
 * `id >= 128` check could refuse it, and silently overwrote sprite 0. Same
 * stack slot either way — no ABI change, and a u8 variable still converts. */

/**
 * @brief Set sprite properties
 *
 * @param id Sprite ID (0-127)
 * @param x X position (0-511, negative wraps)
 * @param y Y position (0-255, use OBJ_HIDE_Y to hide): the picture line of
 *          the sprite's top row, 0 being the first visible line — the same
 *          y as bgSetScroll()'s, so a sprite and the background it stands
 *          on take the same camera value. (Until 2026-10-09 the library
 *          stored y - 1 and every sprite was drawn one line too high.)
 * @param tile Tile number (0-511)
 * @param palette Palette (0-7)
 * @param priority Priority (0-3, 3=highest)
 * @param flags Flip flags (bit 6 = H flip, bit 7 = V flip)
 *
 * @note **Performance**: `oamSet()` is written in assembly; about 2,030 master
 * cycles a sprite, the call and its seven arguments included (SlowROM,
 * devtools/libbench, row `oamset`). A game that keeps the attribute byte
 * composed pays about 1,580 with oamSetAttr(); one with arrays of x, y, tile
 * and attribute about 1,150 a sprite with oamSetBatch(). The `oamSetFast()`
 * macro costs more than the call (about 2,590: the compiled C writes each byte
 * through a computed index), and so does `oamSetXYFast()` against oamSetXY()
 * (about 1,920 against 1,330).
 *
 * @note Any integer type works for the coordinates you keep on your side
 * (`u16`, `s16`, struct members or plain variables). Until 2026-09-21 this
 * block warned that separate `u16` variables gave jerky movement and that an
 * `s16` struct was mandatory; that was a compiler defect of early 2026, long
 * fixed — `examples/input/move_sprite` uses plain `u16` and its manifest pins
 * the motion to the pixel. Prefer `s16` when a sprite can leave the screen by
 * the left or the top, so the off-screen test is a signed compare.
 * @see @ref perf "Measured frame costs" — what this call costs per frame in five real scenes.
 */
void oamSet(u16 id, u16 x, u16 y, u16 tile, u16 palette, u16 priority, u16 flags);

/**
 * @brief Set a sprite whose attribute byte the game keeps composed
 *
 * oamSet() with the attribute byte given whole: @p attr is stored as the
 * fourth OAM byte (vhoopppc, as OAM_ATTR() builds it; its bit 0 is bit 8
 * of the tile), the low byte of @p tile as the third. Nothing is shifted
 * or masked, so a game that keeps the byte in its data (one per object or
 * per animation frame) pays neither the composition nor the two extra
 * arguments of oamSet(). Same x, y, ninth x bit, size bit untouched, same
 * invalid-id rule.
 *
 * @param id Sprite ID (0-127)
 * @param x X position (0-511, negative wraps)
 * @param y Y position (0-255), as oamSet() takes it
 * @param tile Tile number: its low byte is stored, bit 8 comes from @p attr
 * @param attr Attribute byte (vhoopppc)
 *
 * @code
 * u8 attr = OAM_ATTR(tile, pal, prio, OBJ_FLIPX);   // once, when it changes
 * oamSetAttr(id, x, y, tile, attr);                 // every frame
 * @endcode
 */
void oamSetAttr(u16 id, u16 x, u16 y, u16 tile, u16 attr);

/**
 * @brief Set sprite X position
 *
 * @param id Sprite ID (0-127)
 * @param x X position
 */
void oamSetX(u16 id, u16 x);

/**
 * @brief Set sprite Y position
 *
 * @param id Sprite ID (0-127)
 * @param y Y position
 */
void oamSetY(u16 id, u16 y);

/**
 * @brief Set sprite position
 *
 * @param id Sprite ID (0-127)
 * @param x X position
 * @param y Y position
 */
void oamSetXY(u16 id, u16 x, u16 y);

/**
 * @brief Read back a sprite's X position
 *
 * What oamSet() / oamSetX() / oamSetXY() last stored, from the OAM shadow:
 * 0-511, the ninth bit included (a value of 256 or more is a sprite partly
 * or wholly off the left edge, as written with a negative X).
 *
 * @param id Sprite ID (0-127)
 * @return X position, 0 for an invalid id
 * @note A hidden sprite reads 257 (see oamHide()).
 */
u16 oamGetX(u16 id);

/**
 * @brief Read back a sprite's Y position
 *
 * The y that was given to oamSet() / oamSetY() / oamSetXY(), which is the
 * OAM byte.
 *
 * @param id Sprite ID (0-127)
 * @return Y position (0-255), 0 for an invalid id
 * @note A hidden sprite reads 240 (see oamHide()).
 */
u8 oamGetY(u16 id);

/**
 * @brief A batch of sprites in world coordinates, for oamPlaceWorld()
 *
 * Structure of arrays: one array per property, one element per sprite,
 * which is what the 65816 indexes cheaply. The arrays may live in ROM, in
 * plain RAM or in `FAR` RAM.
 */
typedef struct {
    const s16 *x;        /**<  0: world x of each sprite's top-left corner */
    const s16 *y;        /**<  4: world y */
    const u8  *tile;     /**<  8: tile number, low byte */
    const u8  *attr;     /**< 12: attribute byte (vhoopppc), as OAM_ATTR() builds it */
    u8  *visible;        /**< 16: out, one byte per sprite: 1 placed, 0 hidden. May be 0 */
    u8   first_id;       /**< 20: OAM id of the first sprite of the batch */
    u8   count;          /**< 21: number of sprites */
    u8   size;           /**< 22: width and height in pixels: 8, 16, 32 or 64 */
    const u8 *order;     /**< 24: optional, one byte per slot: slot i shows sprite order[i]. 0: slot i shows sprite i */
    const u8 *big;       /**< 28: optional, one byte per sprite: not 0 = large (`size_big`), 0 = small (`size`). 0: one size, size bits untouched */
    u8   size_big;       /**< 32: width and height in pixels of a large sprite; read only with `big` */
} OamWorldBatch;

/* Not under the host's syntax check (clang, 8-byte pointers): the layout
 * that matters is cc65816's, 4 bytes a pointer. */
#ifndef __clang__
_Static_assert(__builtin_offsetof(OamWorldBatch, y) == 4, "OamWorldBatch.y offset (sprite_world.asm)");
_Static_assert(__builtin_offsetof(OamWorldBatch, tile) == 8, "OamWorldBatch.tile offset (sprite_world.asm)");
_Static_assert(__builtin_offsetof(OamWorldBatch, attr) == 12, "OamWorldBatch.attr offset (sprite_world.asm)");
_Static_assert(__builtin_offsetof(OamWorldBatch, visible) == 16, "OamWorldBatch.visible offset (sprite_world.asm)");
_Static_assert(__builtin_offsetof(OamWorldBatch, first_id) == 20, "OamWorldBatch.first_id offset (sprite_world.asm)");
_Static_assert(__builtin_offsetof(OamWorldBatch, count) == 21, "OamWorldBatch.count offset (sprite_world.asm)");
_Static_assert(__builtin_offsetof(OamWorldBatch, size) == 22, "OamWorldBatch.size offset (sprite_world.asm)");
_Static_assert(__builtin_offsetof(OamWorldBatch, order) == 24, "OamWorldBatch.order offset (sprite_world.asm)");
_Static_assert(__builtin_offsetof(OamWorldBatch, big) == 28, "OamWorldBatch.big offset (sprite_world.asm)");
_Static_assert(__builtin_offsetof(OamWorldBatch, size_big) == 32, "OamWorldBatch.size_big offset (sprite_world.asm)");
#endif

/**
 * @brief Place a batch of world-space sprites: camera, culling, OAM, in one call
 *
 * For each sprite of the batch: screen position = world position - camera.
 * A sprite that is on screen, even partly, gets its x, y, tile, attribute
 * and ninth x bit written; any other is hidden the way oamHide() hides.
 * The loop a scrolling game runs every frame, in assembly (issue #165).
 *
 * - **Culling is by `size`, on both axes.** A 32x32 sprite at x = -31 is
 *   still drawn, with its ninth x bit set; at x = -32 it is hidden.
 * - **`visible[]`** tells the game which sprites were placed, so that it
 *   can skip its own work (animation, streaming) for the others without
 *   testing again. Pass 0 if it is not wanted.
 * - **Without `big`, the size bit is not touched**: set it once with
 *   oamSetSize(). The batch has one size, `size`.
 * - **`big`, for sprites of two sizes in one drawing order.** One byte per
 *   sprite (indexed by the sprite, as `tile`): 0 is small, `size` pixels,
 *   any other value large, `size_big` pixels (the two sizes the game chose
 *   with oamInit(), e.g. OBJ_SIZE16_L32: 16 and 32). The screen test
 *   uses each sprite's own size, and the call writes the size bit of every
 *   slot of the batch: set for a placed large sprite, clear for a placed
 *   small one AND for every hidden slot (a hidden entry is small). Two calls of one size each would put the sprites
 *   in OAM order by size, which is not the game's drawing order. Only the
 *   byte is read, but as a word: the byte after the last sprite's is read
 *   too, as for any array (harmless in RAM and ROM).
 *   Cost, measured (devtools/placebench, rows `mix`, SlowROM): about
 *   1 090 master cycles a placed small sprite, 1 200 a large one and 770
 *   a hidden one in a large batch (with `order`, about 100 more each);
 *   a call of one sprite about 6 800, since a batch with `big` always
 *   takes the path of the large batches.
 * - **`cam_y` is the y you give bgSetScroll()**: a sprite and the
 *   background it stands on take the same camera value.
 * - A batch that runs past sprite 127 stops there.
 * - **`order`, for a game that sorts its sprites by depth.** OAM order is
 *   drawing order: of two sprites, the lower id is in front, whatever
 *   their priority bits (those place a sprite against the backgrounds
 *   only). Without `order`, slot `first_id + i` shows element i of the
 *   arrays, so a game that sorts every frame has to move x, y, tile and
 *   attr with the sort. With `order`, slot `first_id + i` shows sprite
 *   `order[i]`: the arrays stay indexed by the sprite and the sort permutes
 *   `count` bytes. `visible[]` stays indexed by the sprite. An `order`
 *   byte that is not under `count` hides its slot. A batch declared without
 *   the field (the eight initialisers of the example below) has `order` 0,
 *   and `big` 0 likewise.
 *   Cost, measured (devtools/placebench, SlowROM): with `order`, about
 *   230 master cycles more a placed sprite, 260 a hidden one.
 * - **Cost** (devtools/placebench, master cycles, SlowROM): a call of one
 *   sprite about 3 300; in a large batch, about 940 a placed sprite and
 *   590 a hidden one (FastROM: 2 800, 810, 510). The code is about 13 KB,
 *   placed by the linker in any bank.
 * - **What the call touches besides the OAM shadow and `visible[]`**: the
 *   two camera arguments it was given are left as they were; the tile and
 *   attribute bytes of a sprite it hides are left as they were (only x, y
 *   and the ninth x bit say hidden, as oamHide() does); it uses up to 30
 *   bytes of the `tcc__lf` block as scratch (all 40 with `big`), which the
 *   ABI gives any callee (compiler/ABI.md). Within the call, the ninth x
 *   bits of a group of eight OAM entries are written together after the
 *   group's entries.
 *
 * @param batch The sprites (see OamWorldBatch)
 * @param cam_x World x of the screen's left edge
 * @param cam_y World y of the screen's first line
 *
 * @code
 * static s16 ax[12], ay[12];              // moved by the game
 * static u8  atile[12], aattr[12], aseen[12];
 * static const OamWorldBatch actors = {
 *     ax, ay, atile, aattr, aseen, 0, 12, 32
 * };
 *
 * oamPlaceWorld(&actors, cam_x, cam_y);   // every frame, after the game moved them
 *
 * // sorted by depth: the arrays stay where they are, the game sorts 12 bytes
 * static u8 by_depth[12];                 // by_depth[0]: the actor in front
 * static const OamWorldBatch sorted = {
 *     ax, ay, atile, aattr, aseen, 0, 12, 32, by_depth
 * };
 *
 * // two sizes in one order, oamInit(OBJ_SIZE16_L32, ...): abig[i] != 0 is 32x32
 * static u8 abig[12];
 * static const OamWorldBatch mixed = {
 *     ax, ay, atile, aattr, aseen, 0, 12, 16, by_depth, abig, 32
 * };
 * @endcode
 */
void oamPlaceWorld(const OamWorldBatch *batch, u16 cam_x, u16 cam_y);

/**
 * @brief Set sprite tile
 *
 * @param id Sprite ID (0-127)
 * @param tile Tile number (0-511)
 */
void oamSetTile(u16 id, u16 tile);

/* Note: there is deliberately no oamSetVisible(id, show) — SNES sprite
 * visibility is Y-position-based, so a "show" call can't know which Y to
 * restore and could only be a silent no-op (which the removed v0.x
 * function was). Use oamHide() to hide and oamSetY()/oamSet() with a
 * valid Y to show. */

/**
 * @brief Park a sprite off screen.
 *
 * Use this for **anything outside the camera**. OAM X is 9 bits and Y is
 * 8: a sprite drawn at a position beyond the screen does not disappear,
 * its coordinates WRAP and it reappears somewhere plausible. In a
 * scrolling world that reads as an entity standing where no entity is —
 * a villager inside a wall — which you find by looking at the screen,
 * not by reading the code.
 *
 * @code
 * s16 sx = (s16)world_x - (s16)cam_x;
 * s16 sy = (s16)world_y - (s16)cam_y;
 * if (sx < -16 || sx > 255 || sy < -16 || sy > 223) {
 *     oamHide(id);
 * } else {
 *     oamSet(id, (u16)sx, (u16)sy, tile, pal, prio, 0);
 * }
 * @endcode
 *
 * Sets Y to OBJ_HIDE_Y **and** X's high bit, because Y=240 alone still
 * wraps for sprites taller than 16 px. That is why this is a function
 * and not a `oamSetXY(id, 0, 240)` you write yourself.
 *
 * @param id Sprite ID (0-127)
 *
 * @see examples/demos/rpg — culls its villagers this way
 * @see @ref perf "Measured frame costs" — what this call costs per frame in five real scenes.
 */
void oamHide(u16 id);

/**
 * @brief Park a run of sprites off screen in one call.
 *
 * Does to sprites @p first to @p first + @p count - 1 what oamHide() does
 * to one: Y = OBJ_HIDE_Y, X = 257, tile, attributes and size untouched. A
 * scene that clears or parks many sprites a frame (a pool of effects, the
 * sprites a screen no longer shows) pays, the call included: 1,710 master
 * cycles for one sprite, 2,750 for 4, 4,610 for 32, 10,160 for all 128,
 * about 58 a sprite past the first few; a loop of oamHide() costs about 800
 * a sprite (SlowROM, devtools/libbench, rows hide1, hiderange, hide128,
 * hideeach).
 *
 * @param first First sprite ID (0-127); at 128 or more nothing is done
 * @param count How many; the run is cut at sprite 127, 0 does nothing
 *
 * @see oamHide()
 */
void oamHideRange(u16 first, u16 count);

/**
 * @brief Set sprite size (large/small)
 *
 * @param id Sprite ID (0-127)
 * @param large TRUE for large size, FALSE for small
 * @see @ref perf "Measured frame costs" — what this call costs per frame in five real scenes.
 */
void oamSetSize(u16 id, u16 large);

/*============================================================================
 * OAM Update
 *============================================================================*/

/**
 * @brief Copy OAM buffer to hardware
 *
 * Call during VBlank to update sprite display.
 *
 * @code
 * WaitForVBlank();
 * oamUpdate();
 * @endcode
 */
void oamUpdate(void);

/**
 * @brief Clear all sprites
 *
 * Hides all sprites by moving them off-screen.
 */
void oamClear(void);

/*============================================================================
 * Metasprites
 *============================================================================*/

/**
 * @brief Metasprite item structure (PVSnesLib compatible)
 *
 * Each item represents one hardware sprite within a metasprite.
 * Uses 8-byte alignment for efficient access.
 *
 * @par Tile units (tooling-facing contract)
 * `tile` is in **8x8 OAM character-name units** relative to the base tile,
 * for the sprite sheet as it sits in VRAM. It is NOT a block index: a
 * 16x16 sub-sprite one block to the right of another is `+2` (two 8x8
 * columns), and moving one block row down adds the sheet's row stride
 * (16 names for a 128px-wide sheet). `opensnes-sprite sheet --metasprite`
 * emits these names directly; editors composing their own sheet
 * (Cooper) compute them from their own geometry.
 */
typedef struct {
    s16 dx;         /**< X offset from metasprite origin */
    s16 dy;         /**< Y offset from metasprite origin */
    u16 tile;       /**< Character name offset from base, 8x8 units (see above) */
    u8 attr;        /**< Attributes: flip flags, palette offset, priority */
    u8 reserved;    /**< Padding for 8-byte alignment */
} MetaspriteItem;

/** @brief PVSnesLib compatibility typedef */
typedef MetaspriteItem t_metasprite;

/** @brief Metasprite item macro (PVSnesLib compatible) */
#define METASPR_ITEM(dx, dy, tile, attr) { (dx), (dy), (tile), (attr), 0 }

/** @brief End marker for metasprite data (dx = -128) */
#define METASPR_TERM { -128, 0, 0, 0, 0 }

/** @brief Legacy end marker value */
#define metasprite_end (-128)

/** @brief Metasprite palette attribute macro */
#define OBJ_PAL(pal)    ((pal) << 1)

/** @brief Metasprite priority attribute macro */
#define OBJ_PRIO(prio)  ((prio) << 4)

/** @brief Metasprite horizontal flip flag */
#define OBJ_FLIPX       0x40

/** @brief Metasprite vertical flip flag */
#define OBJ_FLIPY       0x80

/** @brief OAM attribute bit 0: second name table select (tile numbers 256+) */
#define OBJ_NAMETABLE_HIGH  0x01

/**
 * @brief What stays the same from one frame of a metasprite to the next
 *
 * Declare one per character, usually `static const`; the frame, the
 * position and the flip are given at each call.
 */
typedef struct {
    u16 baseTile;     /**< Tile number added to each item's tile offset */
    u8  basePalette;  /**< Palette (0-7) for the items that name none */
    u8  size;         /**< OBJ_SMALL or OBJ_LARGE, for every piece */
    u8  pieceSize;    /**< Pixels of one piece (8, 16, 32 or 64): the size
                       *   `size` selects in your OBJSEL mode. Read only
                       *   when flipping */
    u8  width;        /**< Width of the whole metasprite in pixels. Read
                       *   only when flipping */
    u8  height;       /**< Height of the whole metasprite in pixels. Read
                       *   only when flipping */
} MetaspriteStyle;

/**
 * @brief Draw one frame of a metasprite
 *
 * Draws a multi-tile sprite composed of multiple hardware sprites. The
 * frame is an array of MetaspriteItem terminated by METASPR_TERM — what
 * animTickMeta() returns, or a table of your own.
 *
 * @param startId First sprite ID to use (0-127)
 * @param x X position of the metasprite origin
 * @param y Y position of the metasprite origin
 * @param frame The frame to draw (MetaspriteItem[])
 * @param style Base tile, palette, size and extent (see MetaspriteStyle)
 * @param flip 0, or OBJ_FLIPX and / or OBJ_FLIPY to mirror the whole
 *             metasprite inside its `width` x `height` box. Each piece is
 *             moved to the mirrored place and its own flip bit toggled.
 *
 * @return The next free sprite id (startId + the number of sprites drawn) —
 *         chain calls with it: `id = oamDrawMetasprite(id, ...)`. Items
 *         that fall off screen are skipped WITHOUT consuming an id, so the
 *         count varies per frame: hide the ids you used last frame and no
 *         longer use.
 *
 * @code
 * // A 32x32 character made of four 16x16 sprites
 * const MetaspriteItem hero_frame0[] = {
 *     METASPR_ITEM(0,  0,  0, OBJ_PRIO(2)),   // Top-left
 *     METASPR_ITEM(16, 0,  1, OBJ_PRIO(2)),   // Top-right
 *     METASPR_ITEM(0,  16, 2, OBJ_PRIO(2)),   // Bottom-left
 *     METASPR_ITEM(16, 16, 3, OBJ_PRIO(2)),   // Bottom-right
 *     METASPR_TERM
 * };
 * static const MetaspriteStyle hero_style = {
 *     .baseTile = 0, .basePalette = 0, .size = OBJ_LARGE,
 *     .pieceSize = 16, .width = 32, .height = 32,
 * };
 *
 * oamDrawMetasprite(0, 100, 80, hero_frame0, &hero_style, 0);          // facing right
 * oamDrawMetasprite(0, 100, 80, hero_frame0, &hero_style, OBJ_FLIPX);  // facing left
 * @endcode
 * @see @ref perf "Measured frame costs" — what this call costs per frame in five real scenes.
 */
u16 oamDrawMetasprite(u16 startId, s16 x, s16 y, const MetaspriteItem *frame,
                      const MetaspriteStyle *style, u8 flip);

/*============================================================================
 * Dynamic Sprite Engine
 *============================================================================*/

/**
 * @brief Configuration for the dynamic sprite engine.
 *
 * Pass this to `oamDynamicInit` instead of the 5 positional arguments of
 * `oamInitDynamicSprite`. Equivalent at runtime; clearer at the call site
 * and easier to evolve without breaking existing callers.
 */
typedef struct {
    u16 vramLarge;      /**< VRAM base for large-size tile pool (was gfxsp0adr).
                         *   Only 0x0000 is honoured today: OBJSEL's name base is
                         *   written as 0 and the tile-number tables are fixed, so
                         *   another value sends the tiles one way and OAM the other */
    u16 vramSmall;      /**< VRAM base for small-size tile pool (was gfxsp1adr).
                         *   Only 0x1000 is honoured today, for the same reason */
    u16 slotLargeInit;  /**< Initial OAM slot for large sprites (was oamsp0init) */
    u16 slotSmallInit;  /**< Initial OAM slot for small sprites (was oamsp1init) */
    u8  sizeMode;       /**< OBJ_SIZE_* — defines the small/large pixel sizes */
} OamDynamicConfig;

/**
 * @brief Initialize the dynamic sprite engine from a config struct.
 *
 * Preferred over `oamInitDynamicSprite` — the struct-based form makes the
 * intent of each parameter visible at the call site and survives future
 * additions without a signature break.
 *
 * @param cfg Configuration (caller-owned; the engine reads it once).
 *
 * @code
 * static const OamDynamicConfig dyn = {
 *     .vramLarge      = 0x0000,
 *     .vramSmall      = 0x1000,
 *     .slotLargeInit  = 0,
 *     .slotSmallInit  = 0,
 *     .sizeMode       = OBJ_SIZE16_L32,
 * };
 * oamDynamicInit(&dyn);
 * @endcode
 */
void oamDynamicInit(const OamDynamicConfig *cfg);

/**
 * @brief Override the dispatched pixel size for a dynamic sprite slot.
 *
 * Optional companion to `oamDynamicDraw`. By default each slot dispatches
 * to the "large" half of the size pair set at init. Call this to make a
 * specific slot use a different pixel size (8, 16, or 32) — typical when
 * mixing small and large dynamic sprites under the same mode pair.
 *
 * Pass 0 to clear the override and revert to the mode default.
 *
 * @param id   Sprite slot id (0-127)
 * @param size Pixel size: 8, 16, or 32 (or 0 to clear)
 */
void oamDynamicSetSize(u16 id, u8 size);

/**
 * @brief Draw a dynamic sprite — engine picks the size routine.
 *
 * Preferred entry point — replaces the manual choice between
 * `oamDynamic8Draw` / `oamDynamic16Draw` / `oamDynamic32Draw`. The engine
 * uses the per-sprite size set via `oamDynamicSetSize` if any; otherwise
 * it falls back to the "large" pixel size of the size pair selected at
 * init by `oamInitDynamicSprite` (or `oamDynamicInit`).
 *
 * 64x64 dynamic streaming is not currently supported; calls that would
 * resolve to 64x64 are silently skipped.
 *
 * **Slots.** One frame draws at most OAM_DYNAMIC_SLOTS_32 (16) sprites of
 * 32x32, OAM_DYNAMIC_SLOTS_16 (64) of 16x16, OAM_DYNAMIC_SLOTS_8 (128) of
 * 8x8, and 128 in all; the slots before the config's slotLargeInit /
 * slotSmallInit count as taken (slotLargeInit = 4: twelve 32x32). A draw past them is **refused**: the sprite is not drawn this frame
 * (no OAM entry: hidden), nothing is queued, its oamrefresh flag stays set,
 * and oam_dynamic_refused counts it. The slots go in call order, so the
 * sprites drawn last are the ones refused. A size that is neither half of the
 * size pair (an 8x8 under OBJ_SIZE32_L64, a 16x16 under OBJ_SIZE8_L32, ...) is
 * refused the same way, takes no slot, and is counted too.
 *
 * **Uploads.** A sprite whose oamrefresh is set queues its frame's tiles
 * (the flag is then cleared). The NMI hook sends queued frames oldest first,
 * each one whole, while they fit its VBlank budget
 * (oamDynamicSetVBlankBudget()), and keeps the others, in order, for the
 * next VBlank. A sprite whose frame waits is shown at its new position with
 * the tiles of its previous frame, complete, until its frame is sent. A
 * sprite that has just taken a slot (first draw, or a call order that moved
 * it) shows, for that time, what the slot held before.
 *
 * @param id Index into oambuffer array (0-127)
 * @see @ref perf "Measured frame costs" — what this call costs per frame in five real scenes.
 */
void oamDynamicDraw(u16 id);

/**
 * @brief Draws refused by the dynamic engine since oamDynamicInit()
 *
 * A draw with no slot of its size left, or past 128 OAM entries in the
 * frame (see oamDynamicDraw()). 0 on a scene that fits. Wraps at 65536.
 * Allocated by the sprite_dynamic module.
 */
extern u16 oam_dynamic_refused;

/**
 * @brief Set how many bytes the dynamic engine's NMI hook may send per VBlank
 *
 * The hook runs at the start of the NMI, before the OAM DMA, and sends
 * queued frames while their cost (OAM_DYNAMIC_COST_32 / _16 / _8: the bytes
 * and the hook's own time) fits this budget; the rest waits for the next
 * VBlank, in order. oamDynamicInit() sets OAM_DYNAMIC_BUDGET_NTSC, or
 * OAM_DYNAMIC_BUDGET_PAL on a PAL console: call this after it.
 *
 * The budget is the engine's share of the blank. The rest of the NMI (the
 * OAM DMA, a tilemap flush, the callback) and what the game sends after
 * WaitForVBlank() (vramQueueFlush()) share the same blank: about 6 000
 * bytes of it on NTSC (37 lines of 165 bytes). Measured on luna
 * (`make bench-slots`, fixture `stress/dyn_budget`): the NTSC default, a
 * 544-byte OAM DMA and a 288-byte queue flushed after WaitForVBlank() write
 * nothing outside the blank. A game that sends more there lowers it; a game
 * with nothing else to send may raise it, and measures.
 *
 * The budget is set for a 224-line frame. While overscan is on
 * (videoSetOverscan(1): the blank starts at line 240, 22 lines on NTSC),
 * the hook sends within the budget less OAM_DYNAMIC_BUDGET_OVERSCAN, at
 * least one 32x32 frame: 1 165 bytes from the NTSC default (one 32x32
 * frame a VBlank), 9 415 from the PAL one. It reads the overscan at every
 * VBlank, so it does not matter whether videoSetOverscan() comes before or
 * after oamDynamicInit(). Measured on luna with the same OAM DMA and queue:
 * nothing outside the blank; under overscan two 32x32 frames a VBlank still
 * fit on NTSC and three did not (eleven and twelve on PAL), the margin the
 * 224-line default keeps (five fit, six did not; fourteen, fifteen on PAL).
 * Under overscan, a budget below OAM_DYNAMIC_COST_32 +
 * OAM_DYNAMIC_BUDGET_OVERSCAN is taken as OAM_DYNAMIC_COST_32.
 *
 * @param bytes Budget in bytes; raised to OAM_DYNAMIC_COST_32 if lower (a
 *              32x32 frame must fit, or it would wait forever)
 */
void oamDynamicSetVBlankBudget(u16 bytes);

/**
 * @brief Block until the dynamic-sprite VRAM tile queue is empty.
 *
 * Called once during init, after queueing the starting frame via
 * `oamDynamicDraw` / `oamMetaDrawDyn`, and **before** `setScreenOn`. The
 * NMI auto-flush hook sends what fits its VBlank budget each VBlank
 * (oamDynamicSetVBlankBudget()), so init sequences that enqueue more than
 * that (typical for metasprites with many sub-sprites) need several
 * VBlanks to complete. This helper loops
 * `WaitForVBlank()` until the queue is empty and tells the NMI hook to
 * skip the end-of-frame "hide stale sprites" step during the drain so
 * the just-drawn sprites are not pushed off-screen between waits.
 *
 * Safe to call only while the screen is in force blank — VRAM writes
 * during active display are silently dropped by the PPU.
 *
 * @code
 * setScreenOff();                  // force blank
 * oamDynamicInit(&dyn);
 * drawAllSprites();                // queues many tile uploads
 * oamDynamicDrainQueue();          // wait until VRAM matches OAM
 * setScreenOn();                   // first frame renders correctly
 * @endcode
 */
void oamDynamicDrainQueue(void);

/*============================================================================
 * Dynamic Metasprite Engine
 *============================================================================*/

/**
 * @brief Draw a dynamic metasprite — engine picks the size routine.
 *
 * Iterates `meta` (a MetaspriteItem array terminated by METASPR_TERM),
 * sets up `oambuffer[id..]` for each sub-sprite, and dispatches to the
 * matching `oamDynamic{8,16,32}Draw` based on the engine's current size
 * pair (set at init via `oamDynamicInit`) and the caller-supplied
 * `size_class`:
 *
 *   - `OBJ_SMALL` → small half of the size pair, with `OBJ_NAMETABLE_HIGH`
 *     ORed into the attribute byte so the tile id reaches the second name
 *     table, where the small dynamic tiles live (uploaded at `vramSmall`,
 *     size bit 0) in every size pair: 8x8 in modes 0-2, 16x16 in modes 3
 *     and 4, 32x32 in mode 5.
 *   - `OBJ_LARGE` → large half of the size pair.
 *
 * Replaces the legacy trio `oamMetaDrawDyn{8,16,32}`. The pixel size is
 * resolved from the engine state, so callers no longer pick a function
 * by sprite size — they just say which half of the pair to use.
 *
 * @param id          Starting oambuffer index (each sub-sprite uses
 *                    `id`, `id+1`, ...).
 * @param x,y         Metasprite origin in screen coordinates.
 * @param meta        MetaspriteItem array, terminated by METASPR_TERM.
 * @param gfxptr      ROM source for the dynamic tile data
 *                    (bank $00 — cc65816 passes 16-bit pointers only).
 * @param size_class  `OBJ_SMALL` (0) or `OBJ_LARGE` (1).
 *
 * @code
 * static const OamDynamicConfig dyn = {
 *     .vramLarge = 0x0000, .vramSmall = 0x1000,
 *     .slotLargeInit = 0,  .slotSmallInit = 0,
 *     .sizeMode = OBJ_SIZE16_L32,
 * };
 * oamDynamicInit(&dyn);
 *
 * const MetaspriteItem hero[] = {
 *     METASPR_ITEM(0,  0,  0, OBJ_PRIO(2)),
 *     METASPR_ITEM(16, 0,  1, OBJ_PRIO(2)),
 *     METASPR_ITEM(0,  16, 2, OBJ_PRIO(2)),
 *     METASPR_ITEM(16, 16, 3, OBJ_PRIO(2)),
 *     METASPR_TERM
 * };
 * oambuffer[0].oamrefresh = 1;
 * oamMetaDrawDyn(0, 100, 80, hero, hero_tiles, OBJ_LARGE);
 * @endcode
 */
void oamMetaDrawDyn(u16 id, s16 x, s16 y,
                    const MetaspriteItem *meta, const u8 *gfxptr, u8 size_class);

/*============================================================================
 * Fast Macro Sprite API
 *
 * Inline alternatives to oamSet/oamSetXY: they write directly to oamMemory[]
 * without a function call.
 *
 * The macros below write the OAM bytes in place, from C. They are NOT
 * cheaper than the assembly setters: measured per sprite (devtools/libbench,
 * SlowROM), oamSetFast() 2,590 master cycles against oamSet() 2,030 and
 * oamSetAttr() 1,580, oamSetXYFast() 1,920 against oamSetXY() 1,330. They
 * stay for code that wants the writes inline; for speed, call the setters.
 *
 * Note: cc65816 does not truly inline 'static inline' functions — they
 * become separate SUPERFREE sections with global labels that conflict
 * across translation units; hence macros.
 *
 * oamMemory[] and oam_update_flag are declared in <snes/system.h>
 * (included automatically via <snes.h>).
 *
 * Usage:
 *   // Pre-compute attribute byte once at init, then per frame:
 *   u8 attr = OAM_ATTR(tile, palette, priority, flags);
 *   oamSetAttr(id, x, y, tile, attr);      // the cheapest full update
 *
 *   // the inline forms
 *   oamSetFast(id, x, y, tile, palette, priority, flags);
 *   oamSetXYFast(id, x, y);
 *============================================================================*/

/**
 * @brief Pre-compute OAM attribute byte (vhoopppc)
 *
 * @param _tile Tile number (0-511, only bit 8 used)
 * @param _pal Palette (0-7)
 * @param _prio Priority (0-3)
 * @param _fl Flip flags (bit 6 = H flip, bit 7 = V flip)
 * @return Packed attribute byte
 */
#define OAM_ATTR(_tile, _pal, _prio, _fl) \
    ((u8)(((_fl) & 0xC0) | \
          (((_prio) & 0x03) << 4) | \
          (((_pal) & 0x07) << 1) | \
          (((_tile) >> 8) & 0x01)))

/**
 * @brief X-high-bit mask for a sprite slot (0-3 within a high-table byte)
 *
 * Each high-table byte covers 4 sprites. Bit 0 of each 2-bit pair is the
 * X high bit. This macro returns the mask for the X-high bit of the given slot.
 */
#define OAM_XHI_MASK(_slot) \
    ((u8)((_slot) == 0 ? 0x01 : (_slot) == 1 ? 0x04 : \
          (_slot) == 2 ? 0x10 : 0x40))

/**
 * @brief Set sprite properties with inline writes
 *
 * Same parameters and behavior as oamSet(), written directly to
 * oamMemory[] instead of a call. Measured slower than the call (see above).
 *
 * @param _id Sprite ID (0-127)
 * @param _x X position (0-511)
 * @param _y Y position (0-255)
 * @param _tile Tile number (0-511)
 * @param _pal Palette (0-7)
 * @param _prio Priority (0-3)
 * @param _fl Flip flags (bit 6 = H flip, bit 7 = V flip)
 */
#define oamSetFast(_id, _x, _y, _tile, _pal, _prio, _fl) do { \
    u16 _off = (u16)(_id) << 2; \
    oamMemory[_off + 0] = (u8)((_x) & 0xFF); \
    oamMemory[_off + 1] = (u8)((_y) & 0xFF); \
    oamMemory[_off + 2] = (u8)((_tile) & 0xFF); \
    oamMemory[_off + 3] = OAM_ATTR(_tile, _pal, _prio, _fl); \
    u16 _ext = 512 + ((u16)(_id) >> 2); \
    u16 _sl = (u16)(_id) & 0x03; \
    u8 _xhi = OAM_XHI_MASK(_sl); \
    if ((_x) & 0x100) \
        oamMemory[_ext] |= _xhi; \
    else \
        oamMemory[_ext] &= ~_xhi; \
    oam_update_flag = 1; \
} while(0)

/**
 * @brief Update sprite position only (most common per-frame operation)
 *
 * Writes only X, Y and the X high bit, inline. Measured slower than
 * oamSetXY() (see above).
 *
 * @param _id Sprite ID (0-127)
 * @param _x X position (0-511)
 * @param _y Y position (0-255)
 */
#define oamSetXYFast(_id, _x, _y) do { \
    u16 _off = (u16)(_id) << 2; \
    oamMemory[_off + 0] = (u8)((_x) & 0xFF); \
    oamMemory[_off + 1] = (u8)((_y) & 0xFF); \
    u16 _ext = 512 + ((u16)(_id) >> 2); \
    u16 _sl = (u16)(_id) & 0x03; \
    u8 _xhi = OAM_XHI_MASK(_sl); \
    if ((_x) & 0x100) \
        oamMemory[_ext] |= _xhi; \
    else \
        oamMemory[_ext] &= ~_xhi; \
    oam_update_flag = 1; \
} while(0)

/**
 * @brief A batch of sprites in screen coordinates, for oamSetBatch()
 *
 * Structure of arrays, as OamWorldBatch. The arrays may live in ROM, in
 * plain RAM or in `FAR` RAM.
 */
typedef struct {
    const s16 *x;        /**<  0: screen x of each sprite, 0-511 as oamSetXY() takes it */
    const s16 *y;        /**<  4: screen y (the low byte is the OAM byte) */
    const u8  *tile;     /**<  8: tile number, low byte. May be 0: the tile bytes stay as they are */
    const u8  *attr;     /**< 12: attribute byte (vhoopppc), as OAM_ATTR() builds it. May be 0 */
    u8   first_id;       /**< 16: OAM id of the first sprite of the batch */
    u8   count;          /**< 17: number of sprites */
} OamBatch;

#ifndef __clang__
_Static_assert(__builtin_offsetof(OamBatch, y) == 4, "OamBatch.y offset (sprite_batch.asm)");
_Static_assert(__builtin_offsetof(OamBatch, tile) == 8, "OamBatch.tile offset (sprite_batch.asm)");
_Static_assert(__builtin_offsetof(OamBatch, attr) == 12, "OamBatch.attr offset (sprite_batch.asm)");
_Static_assert(__builtin_offsetof(OamBatch, first_id) == 16, "OamBatch.first_id offset (sprite_batch.asm)");
_Static_assert(__builtin_offsetof(OamBatch, count) == 17, "OamBatch.count offset (sprite_batch.asm)");
#endif

/**
 * @brief Write the OAM entries of N sprites from parallel arrays, in one call
 *
 * The emission half of a game with many alike objects: the game moves its
 * objects (its code, its policy: movement, respawn, how many), and this
 * writes the result, a loop in assembly with no call per sprite.
 *
 * - **x and y are screen coordinates**, with oamSetXY()'s meaning: x of
 *   0-511 (or a negative s16, whose ninth bit is the OAM's), y low byte.
 * - **`tile` and `attr` are optional.** A game whose objects never change
 *   tile writes them once (oamSet()) and passes 0 for both: only x, y and
 *   the ninth x bit are then written, the cheapest path. Give one, the
 *   other or both for what changes.
 * - **The size bit is not touched**: set it once with oamSetSize().
 * - A batch that runs past sprite 127 stops there; `count` 0 does nothing.
 * - **It pays when the arrays already exist.** A game whose objects move
 *   and mask one by one in their own loop, and would have to build x and y
 *   arrays only to hand them over, measured +1.4 % a step: write them with
 *   oamSet() / oamSetXYFast() in that loop instead.
 * - **Opt-in module**: add `sprite_batch` to `LIB_MODULES`. A ROM that does
 *   not call it does not carry it.
 *
 * @param batch The sprites (see OamBatch)
 *
 * @code
 * static s16 bx[32], by[32];              // moved by the game
 * static const OamBatch shots = { bx, by, 0, 0, 0, 32 };
 *
 * oamSetBatch(&shots);                    // every frame, after the game moved them
 * @endcode
 */
void oamSetBatch(const OamBatch *batch);

#endif /* OPENSNES_SPRITE_H */
