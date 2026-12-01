/**
 * @file object.h
 * @brief Game object engine with physics and collision (CONTRIB module)
 *
 * @note This is a contrib module, not core SDK. The implementation lives in
 *       `lib/contrib/object.asm` and is not transitively included by `<snes.h>`.
 *       Examples that use it must `#include <snes/object.h>` explicitly and
 *       list `object` in their Makefile's `LIB_MODULES`. See
 *       `lib/contrib/README.md` for the policy.
 *
 * Provides managed game objects with:
 * - Linked-list management (up to 80 objects, 64 types)
 * - Type-based function dispatch (init, update, refresh callbacks)
 * - Map collision detection (with optional slope support)
 * - Fixed-point position and velocity
 * - Object-to-object collision detection
 *
 * ## Workspace Pattern
 *
 * Because the object buffer resides in Bank $7E (not directly accessible from C),
 * a workspace pattern is used. Before each C callback, the engine copies the
 * current object's data to `objWorkspace`. After the callback returns,
 * changes are copied back.
 *
 * @code
 * #include <snes.h>
 * #include <snes/object.h>
 *
 * void enemy_update(u16 idx) {
 *     // objWorkspace is pre-populated with current object data
 *     if (objWorkspace.action == ACT_WALK) {
 *         objWorkspace.xvel = 0x0100;
 *     }
 *     // Call engine functions (they sync workspace automatically)
 *     objCollidMap(idx);
 *     objUpdateXY(idx);
 *     // Read updated position from workspace
 *     u16 screenx = objWorkspace.xpos[1] | (objWorkspace.xpos[2] << 8);
 * }
 * @endcode
 *
 * ## Attribution
 *
 * Based on: PVSnesLib object engine by Alekmaul
 * Slope management: Nub1604
 * License: zlib (compatible with MIT)
 */

#ifndef OPENSNES_OBJECT_H
#define OPENSNES_OBJECT_H

#include <snes/types.h>

/*============================================================================
 * Constants
 *============================================================================*/

/** @brief Maximum number of objects in the game */
#define OB_MAX              80

/** @brief Maximum number of object types */
#define OB_TYPE_MAX         64

/** @brief Object size in bytes */
#define OB_SIZE             64

/*============================================================================
 * Object Structure (64 bytes, packed)
 *============================================================================*/

/**
 * @brief Game object data structure
 *
 * Each object is 64 bytes. Fields are accessed through the objWorkspace
 * variable during C callbacks.
 */
typedef struct {
    u16 prev;           /**<  0: Previous object in linked list */
    u16 next;           /**<  2: Next object in linked list */
    u8 type;            /**<  4: Object type (game-defined) */
    u8 nID;             /**<  5: Unique ID in linked list */
    u16 sprnum;         /**<  6: Sprite OAM number (multiple of 4) */
    u16 sprid3216;      /**<  8: Sprite OAM id in sprite memory */
    u16 sprblk3216;     /**< 10: Sprite OAM VRAM block address */
    u8 sprflip;         /**< 12: Sprite flip attribute */
    u8 sprpal;          /**< 13: Sprite palette */
    u16 sprframe;       /**< 14: Current animation frame */
    u8 xpos[3];         /**< 16: X position (24-bit fixed point) */
    u8 ypos[3];         /**< 19: Y position (24-bit fixed point) */
    u16 xofs;           /**< 22: X offset from collision box origin */
    u16 yofs;           /**< 24: Y offset from collision box origin */
    u16 width;          /**< 26: Collision box width */
    u16 height;         /**< 28: Collision box height */
    u16 xmin;           /**< 30: Minimum X boundary */
    u16 xmax;           /**< 32: Maximum X boundary */
    s16 xvel;           /**< 34: X velocity (fixed point) */
    s16 yvel;           /**< 36: Y velocity (fixed point) */
    u16 tilestand;      /**< 38: Tile standing on (from collision) */
    u16 tileabove;      /**< 40: Tile above (from collision) */
    u16 tilesprop;      /**< 42: Tile property standing on */
    u16 tilebprop;      /**< 44: Tile property on left/right side */
    u16 action;         /**< 46: Current action (ACT_STAND, ACT_WALK, etc.) */
    u8 status;          /**< 48: Collision status */
    u8 tempo;           /**< 49: Object tempo counter */
    u8 count;           /**< 50: General-purpose counter */
    u8 dir;             /**< 51: Direction (game-defined) */
    u16 parentID;       /**< 52: Parent object ID (for projectiles) */
    u8 hitpoints;       /**< 54: Hit points */
    u8 sprrefresh;      /**< 55: Set to 1 to refresh sprite */
    u8 onscreen;        /**< 56: 1 if object is visible on screen */
    u8 objnotused[7];   /**< 57-63: Reserved for future use */
} t_objs;

/*============================================================================
 * Compile-time struct layout assertions
 * Must match the .STRUCT t_objs in object.asm exactly.
 *============================================================================*/

_Static_assert(sizeof(t_objs) == 64, "t_objs must be 64 bytes");
_Static_assert(__builtin_offsetof(t_objs, xpos) == 16, "xpos offset mismatch");
_Static_assert(__builtin_offsetof(t_objs, ypos) == 19, "ypos offset mismatch");
_Static_assert(__builtin_offsetof(t_objs, xvel) == 34, "xvel offset mismatch");
_Static_assert(__builtin_offsetof(t_objs, yvel) == 36, "yvel offset mismatch");
_Static_assert(__builtin_offsetof(t_objs, action) == 46, "action offset mismatch");
_Static_assert(__builtin_offsetof(t_objs, type) == 4, "type offset mismatch");
_Static_assert(__builtin_offsetof(t_objs, width) == 26, "width offset mismatch");
_Static_assert(__builtin_offsetof(t_objs, height) == 28, "height offset mismatch");
_Static_assert(__builtin_offsetof(t_objs, status) == 48, "status offset mismatch");
_Static_assert(__builtin_offsetof(t_objs, onscreen) == 56, "onscreen offset mismatch");

/*============================================================================
 * Exported Variables
 *============================================================================*/

/* --- Bank $00 SLOT 1 (C-accessible, < $2000) --- */

/**
 * @brief Object workspace
 *
 * Single 64-byte workspace populated before each C callback.
 * Read/write this in init, update, and refresh callbacks.
 * Changes are automatically copied back to the object buffer.
 *
 * It is a `FAR` object since 2026-10-09 (it sits behind the object pool, in
 * bank $7E, so that the collision routines work on it without copying it):
 * `objWorkspace.field` reads and writes as before, at the same cost; a
 * pointer to it or to one of its fields is a `FAR` pointer.
 */
extern FAR t_objs objWorkspace;

/* Three more variables were exported here until 2026-10-03 (API decision D4:
 * a public header must not claim unprefixed names):
 *   objgetid  -> objGetCurrentId()
 *   objtokill -> objKillCurrent()            (was `objtokill = 1;`)
 *   objptr    -> the return value of objGetPointer()
 * Assembly reads obj_current_id, obj_kill_flag and obj_ptr. */

/* --- Bank $7E SLOT 2 (NOT C-accessible, ASM-only) --- */
/* The actual object buffer array lives in Bank $7E:
 *   objbuffers[OB_MAX]  — 80 x 64 = 5120 bytes
 *   objfctinit/upd/ref  — function pointer tables (256 bytes each)
 * The workspace is owner-tracked (since 2026-09-19): it remembers which slot
 * it mirrors, flushes to that slot before any reload (objNew, objGetPointer,
 * objKill), and every write-back goes to the owner. A callback may therefore
 * look at another object without corrupting its own record.
 *
 * Access these ONLY through the workspace pattern:
 *   objGetPointer(handle) copies objbuffers[N] → objWorkspace
 *   Engine functions copy objWorkspace → objbuffers[N] after callbacks
 */

/*============================================================================
 * Functions
 *============================================================================*/

/**
 * @brief Initialize the object engine
 *
 * Clears all object buffers, resets linked lists, and sets default
 * gravity/friction values. Call once at game start.
 */
void objInitEngine(void);

/**
 * @brief Set gravity and friction values
 *
 * @param objgravity Gravity acceleration per frame (default: 41)
 * @param objfriction Horizontal friction deceleration (default: 16)
 */
void objInitGravity(u16 objgravity, u16 objfriction);

/**
 * @brief Opt into friction for objCollidMap1D()
 *
 * objCollidMap1D() stops an object on a wall but never decelerates it
 * otherwise (PVSnesLib parity; its FRICTION1D constant was defined and never
 * used). A non-zero value here makes every objCollidMap1D() call move xvel
 * AND yvel toward zero by that amount, clamped at zero. objInitEngine()
 * resets it to 0 (off).
 *
 * @param friction Deceleration per call, in 8.8 velocity units (0 = none;
 *                 0x0100, PVSnesLib's unused constant, is one pixel per frame)
 */
void objInitFriction1D(u16 friction);

/** @brief Init callback of an object type, called by objLoadObjects() per table entry */
typedef void (*ObjInitFn)(u16 xp, u16 yp, u16 type, u16 minx, u16 maxx);

/** @brief Update / refresh callback of an object type; @p idx is the slot index */
typedef void (*ObjUpdateFn)(u16 idx);

/**
 * @brief Register callback functions for an object type
 *
 * Typed since 2026-09-19: pass the functions directly, no `(void *)` cast. A
 * callback with the wrong signature is now a compile error instead of a
 * corrupted stack at run time. A null callback is safe — the engine skips it.
 *
 * @param objtype Object type index (0-63)
 * @param initfct Init callback (or 0)
 * @param updfct  Update callback, called per frame (or 0)
 * @param reffct  Refresh callback, called for on-screen objects (or 0)
 */
void objInitFunctions(u8 objtype, ObjInitFn initfct, ObjUpdateFn updfct, ObjUpdateFn reffct);

/**
 * @brief Create a new object
 *
 * @param objtype Object type (0-63)
 * @param x Initial X position in map pixels
 * @param y Initial Y position in map pixels
 * @return Object handle; 0 if no slot is free or if `type` is 64 or more
 *         (`OB_TYPE_MAX`; such a type read past the type tables until
 *         2026-10-04). Also returned by objGetCurrentId().
 *
 * @note After objNew, the new object data is copied to objWorkspace.
 *       Set width, height, and other fields on objWorkspace before returning
 *       from the init callback.
 */
u16 objNew(u8 objtype, u16 x, u16 y);

/**
 * @brief Get pointer to an object from its handle
 *
 * Validates the handle and populates objWorkspace with the object's data.
 *
 * @param objhandle Object handle (from objNew() or objGetCurrentId())
 * @return The slot index + 1 if the handle is live, 0 if it is stale (the
 *         object was killed, or the slot reused) — in which case the
 *         workspace is left alone.
 */
u16 objGetPointer(u16 objhandle);

/**
 * @brief Handle of the last object objNew() created
 *
 * Inside an init callback this is the object being created: objNew() has
 * not returned yet, so its return value is not available there.
 *
 * @code
 * void kitInit(u16 xp, u16 yp, u16 type, u16 minx, u16 maxx) {
 *     objGetPointer(objGetCurrentId());   // load the new object
 *     kit_id = objGetCurrentId();
 * }
 * @endcode
 *
 * @return The handle (0 after objInitEngine(), before any objNew())
 */
u16 objGetCurrentId(void);

/**
 * @brief Kill the object being updated
 *
 * Call it inside an update callback. objUpdateAll() removes the object once
 * the callback returns and its workspace has been written back, the only
 * safe moment. It does nothing in a refresh callback until the next update
 * pass.
 */
void objKillCurrent(void);

/**
 * @brief Kill an object
 *
 * @warning From an update callback, kill only the current object
 *          (objKillCurrent()): objUpdateAll() has already read the next
 *          object's link, so killing THAT object from here makes the loop
 *          continue into the free list.
 *
 * @param objhandle Object handle
 */
void objKill(u16 objhandle);

/**
 * @brief Kill all active objects
 */
void objKillAll(void);

/**
 * @brief Load objects from a data table
 *
 * Table format: [x:u16, y:u16, type:u16, minx:u16, maxx:u16]... terminated by 0xFFFF.
 * Calls each type's init function for every object loaded.
 *
 * The table is first copied whole into the engine's buffer: 802 bytes
 * (80 entries and the terminator) whatever its length, so the bytes after
 * a short table are read too and ignored. It may be in ROM (opensnes-level's
 * `.o16`) or built at run time in RAM: plain C RAM, `FAR` RAM or bank $7F.
 * From ROM the copy is a DMA (about 6,400 master cycles); from RAM it is
 * done by the CPU (`mvn`, about 43,000), since the console cannot DMA from
 * RAM into RAM. A table in plain C RAM is read through bank $7E, the same
 * bytes, so the read past its end stays in RAM.
 *
 * @param sourceO Pointer to object data table (any bank)
 */
void objLoadObjects(const u8 *sourceO);

/**
 * @brief Update all active objects
 *
 * Iterates through all active objects. For each object within the
 * "virtual screen" (-64 to 320 X, -64 to 288 Y), calls the type's
 * update function with objWorkspace pre-populated.
 */
void objUpdateAll(void);

/**
 * @brief Refresh sprites for all on-screen objects
 *
 * Calls the refresh function for objects that are on screen
 * (-32 to 256 X, -32 to 224 Y). Useful to avoid flickering
 * in scrolling games.
 */
void objRefreshAll(void);

/**
 * @brief Check object collision with map tiles
 *
 * Tests collision in Y (gravity/jumping) then X (walls).
 * Updates tilestand, tileabove, tilesprop, tilebprop in objWorkspace.
 * Applies friction to X velocity. Applies gravity if airborne.
 *
 * @param objindex Slot index (as received in an update callback) or the
 *                 handle from objNew() — see "Index or handle" below
 *
 * @note Syncs objWorkspace before and after — safe to call from C callbacks.
 */
void objCollidMap(u16 objindex);

/**
 * @brief Check object collision with map tiles including slopes
 *
 * Like objCollidMap but also handles slope tiles (T_SLOPEU1..T_SLOPEUD2).
 *
 * @param objindex Slot index or handle
 */
void objCollidMapWithSlopes(u16 objindex);

/**
 * @brief Check object collision with map (no gravity)
 *
 * For top-down movement without gravity.
 *
 * @param objindex Slot index or handle
 */
void objCollidMap1D(u16 objindex);

/**
 * @brief Test collision between two objects
 *
 * Uses AABB (axis-aligned bounding box) collision.
 *
 * @par Index or handle
 * A handle is `(id << 8) | index`. objKill() and objGetPointer() need the
 * whole handle (the id byte is how a stale one is detected); this function,
 * objCollidMap(), objCollidMapWithSlopes(), objCollidMap1D() and
 * objUpdateXY() work on a live slot and use the index only. Since 2026-09-21
 * they mask the id byte themselves, so a callback's @c idx and a handle both
 * work. Before that a handle's id byte was shifted into the buffer offset and
 * the routine silently worked on memory past the pool. Since 2026-10-05 an
 * index of 80 or more (`OB_MAX` slots) returns at once — 0 here, no change
 * elsewhere; before, it addressed the engine's own state past the pool.
 *
 * The id byte counts 1..255 and wraps (0 is never used): a handle kept
 * across 255 or more objNew() calls can match a reused slot and pass as
 * live. Re-fetch handles you keep for long, or check the object's type.
 *
 * @param idx1 First object: slot index or handle
 * @param idx2 Second object: slot index or handle
 * @return 1 if collision detected, 0 otherwise
 */
u16 objCollidObj(u16 idx1, u16 idx2);

/**
 * @brief Update object position from velocity
 *
 * Adds xvel/yvel to xpos/ypos (24-bit fixed point).
 *
 * @param objindex Slot index (the one passed to your update callback) or
 *                 the handle from objNew()
 *
 * @note Syncs objWorkspace before and after.
 */
void objUpdateXY(u16 objindex);

#endif /* OPENSNES_OBJECT_H */
