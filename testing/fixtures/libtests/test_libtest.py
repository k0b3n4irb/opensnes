#!/usr/bin/env python3
"""Runtime assertions for lib/source functions (libtest.sfc).

Builds nothing — assumes `make` produced libtest.sfc. Resolves each result
global from the .sym and asserts its WRAM value via `luna state --assert`.
This is the execution gate the library lacks: examples only exercise lib
functions transitively, and the visual-regression hash can't see a wrong
return value that doesn't change pixels.

Vectors covered (see main.c):
  - math: div16/mod16 (incl. divisor-0 contract and the 65535/1 worst
    case of the old O(quotient) loop), mul16, sqrt16, fixMul/fixDiv/fixLerp
    and fix32Mul/fix32Div (L2b)
  - text: cursor row wrap — the tilemapBuffer overflow guard
  - L2c (2026-09-15): collision (rect/point/tile), sram round trip in bank
    $70, the raw IRQ path (V/H timer counts), console region + vblank
    getters, and the window module asserted on luna's PPU register view
    (`luna state` JSON: windows, w12sel, w34sel, wobjsel, wbglog, wobjlog,
    tmw, tsw) — write-only registers the WRAM oracle cannot see.

`--region pal` runs the same ROM under `--force-region pal`: isPAL() /
isPAL() must then read 1 and every other vector must hold (the PAL pass of
the gaps review, R2).
"""
from __future__ import annotations

import argparse
import json
import subprocess

import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
REPO = HERE.parents[2]
sys.path.insert(0, str(REPO / "testing"))
from lib import find_luna, assert_mem, dump_vram  # noqa: E402

ROM = HERE / "libtest.sfc"
# audioInit() blocks on the APU IPL boot + driver upload (~1.5M CPU
# instructions) before the rest of the fixture runs — hence the budget.
STEPS = 6_000_000   # 3 M until 2026-10-12: the glyph reference on far pointers needs the fourth;
                    # 5 M until 2026-11-07: the DMA end check's frames reach r_done at ~5.3 M under PAL


# The map walk of main.c (2026-11-11): the formulas of data.asm's mapgen and
# mapgen_tiles, and the camera where the walk ends (in tiles).
MAPGEN_W, MAPGEN_H = 80, 40
MAPWALK_END = (35, 6)


def mapgen_entry(i: int) -> int:
    return ((i * 37) & 0x3FF) | (((i * 5) & 15) << 10) | (((i >> 3) & 3) << 14)


def mapgen_tile(k: int) -> int:
    return ((k * 11) & 0x3FF) | ((k & 7) << 10) | (((k >> 3) & 3) << 14)


def _words(ws: list[int]) -> int:
    """16-bit words, little-endian, packed as one integer (an array global)."""
    return sum(w << (16 * i) for i, w in enumerate(ws))


# (global, width-bytes, expected-value)
CASES = [
    ("r_div_a",    2, 14),
    ("r_mod_a",    2, 2),
    ("r_div_max",  2, 65535),
    ("r_div_zero", 2, 0),
    ("r_mod_zero", 2, 0),
    ("r_mul",      2, 5535),
    # tcc_mul32: two u16 take the short path (4 partial products), a high half on either side all ten
    # the non-blocking fade: running, first level, 16 x speed - 1 steps, over, last level, speed 0, level 5
    ("r_fade",    16, 0x50000000f00000000001f000f0001),
    ("r_mul32",   32, 0x5a6c02410110000010000000100000001d4c00001000000000000fffe0001),
    ("r_sdiv_cast", 2, 0xFD9C),  # (s16)-30000/(s16)49 — signed div through casts (#114)
    ("r_nmi_mul",  2, 17243),  # 123*673 & 0xFFFF, computed in the nmiSet callback (#113)
    ("r_nmi_div",  2, 4714),   # 33000/7 in the callback — 8-bit-divisor (hardware) path pre-fix
    ("r_nmi_mod",  2, 2),      # 33000%7 in the callback
    ("r_sqrt",     2, 12),
    # fixed-point helpers (L2b, 2026-09-14): signs, fractions, zero divisor
    ("r_fmul_a",    2, 0x0100), ("r_fmul_neg",  2, 0xFA00), ("r_fmul_frac", 2, 0x0240), ("r_fmul_nn", 2, 0x0100),
    ("r_fdiv_a",    2, 5120),   ("r_fdiv_frac", 2, 64),     ("r_fdiv_neg",  2, 0xFD00), ("r_fdiv_zero", 2, 0),
    ("r_lerp_mid",  2, 12800),  ("r_lerp_t0",   2, 2560),   ("r_lerp_down", 2, 3840),   ("r_lerp_t255", 2, 25500),
    ("r_f32mul",    4, 0x00060000), ("r_f32mul_n", 4, 0xFFFA0000), ("r_f32mul_f", 4, 0x00024000),
    ("r_f32div",    4, 0x00030000), ("r_f32div_n", 4, 0xFFFD0000), ("r_f32div_f", 4, 0x00004000), ("r_f32div_r", 4, 0x00005555),
    ("r_rmw_u8",      2, 200),
    ("r_anim_loop",   2, 10),
    ("r_anim_once",   2, 6),
    ("r_anim_done",   2, 1),
    ("r_anim_switch", 2, 77),
    ("r_anim_cont",   2, 20),
    ("r_anim_stop",   2, 0xFFFF),
    # map getters called from C (issue #103): expected values host-parsed
    # from the committed map_scroll blobs (entry(1280,80)=tile 21,
    # b16[21]=0xFF00=T_SOLID). Pre-fix these read open bus at $00:3000+.
    ("r_map_tile",  2, 518),
    ("r_map_prop",  2, 0xFF00),
    ("r_map_prop0", 2, 0),
    # mapLoad with WRAM sources (2026-12-01), main.c (P) (L) (F): before the
    # fix the tables were DMAed from WRAM to $2180, which writes nothing
    # (r_mram_p read $8080 or 0, r_mram_f the previous load's tables)
    ("r_mram_p", 10, _words([0xA5A0, 0xA5A1, 0xA5A2, 0x2D41, 0])),
    # (L) also pins the map bank kept for a map in the low mirror: $7E, so
    # that the engine's reads past the map never reach the I/O at $2100+
    ("r_mram_l", 12, _words([518, 0xFF00, 3, mapgen_tile(518) | 0x8000,
                             mapgen_tile(3) | 0x4000, 0x7E])),
    ("r_mram_f", 8, _words([0xC3A5, 0xC3A4, mapgen_entry(1) & 0x3FF,
                            (mapgen_entry(6 * MAPGEN_W + 35) & 0x3FF) ^ 0xC3A5])),
    ("s_map_width", 1, 32),
    ("s_cursor_y",  1, 8),
    # audio v2 phase 1: full boot chain (IPL, driver upload, PING) +
    # mirrored master volume. DSP-side effects of the voice setters are
    # asserted by probes/audio_v2.py via spc-dump.
    ("r_audio_ready", 2, 1),
    ("r_audio_vol",   2, 100),
    # phase 2: sample pipeline. load=AUDIO_OK; free = 0xC000-0x0B00-9;
    # slot-0 address = sample base; play returns round-robin voice 0.
    ("r_audio_load513", 2, 0),   # last index byte 0. 2026-10-03: no longer hangs; 2026-10-10: no longer
                                 # depends on the phase of the CPU's polling loop (the end mark is held)
    ("r_audio_load512", 2, 0),   # last index byte $FF: the end mark is $7F
    ("r_audio_load",  2, 0),
    ("r_audio_load770", 2, 0),
    ("r_audio_load10",  2, 0),
    # the sample area reaches $FFC0 while no echo is configured, $C000 after
    ("r_trun_bad", 2, 0),   # textPrint runs: the last column, a newline, code 0x7F
    ("r_lagcb_lags", 2, 4), ("r_lagcb_calls", 2, 4), ("r_lagcb_after", 2, 0),   # nmiSetLag: one call per lag frame, none once cleared
    ("r_pu16_bad", 2, 0), ("r_pu16_n", 2, 19),   # textPrintU16 / textPrintS16: the digits in the text buffer
    ("r_div32_bad", 2, 0), ("r_div32_n", 2, 73),   # 32-bit division vectors: 16-bit and wide divisors, signs
    ("r_audio_phase", 2, 0),     # 400 loads under a long vblank callback, each ending at another phase of the frame
    ("r_audio_free",  2, 0xF4B7),
    ("r_audio_free_echo", 2, 0xDBF7),
    ("r_audio_addr",  2, 0x0B00),
    ("r_audio_voice", 2, 0),
    # phase 3: the DSP->CPU read path — voice 0's envelope is live
    # (looping beep, full-sustain default ADSR) so active == 1.
    ("r_audio_active", 2, 1),
    # L2c: collision — geometry in the main.c comments
    ("r_col_rect", 2, 1), ("r_col_rect_no", 2, 0), ("r_col_pt_in", 2, 1), ("r_col_pt_edge", 2, 0),
    ("r_col_ex", 2, 1), ("r_col_ex_ox", 2, 0xFFFA), ("r_col_ex_oy", 2, 0xFFFA),
    ("r_col_ex_no", 2, 0), ("r_col_ex_no_ox", 2, 0),
    ("r_col_tile", 2, 1), ("r_col_tile0", 2, 0), ("r_col_tile_neg", 2, 1), ("r_col_tile_far", 2, 1),
    ("r_col_tile16", 2, 1), ("r_col_tile8x", 2, 2), ("r_col_rtile0", 2, 0), ("r_col_rtile1", 2, 1),
    ("r_rect_x", 2, 5), ("r_rect_y", 2, 6), ("r_rect_w", 2, 7), ("r_rect_h", 2, 8),
    ("r_rect_px", 2, 0xFFFD), ("r_rect_py", 2, 9), ("r_rect_cx", 2, 18), ("r_rect_cy", 2, 18),
    ("r_rect_in", 2, 1), ("r_rect_out", 2, 0),
    # L2c: sram — bank $70 round trip, offsets, XOR checksum, clear
    ("r_sram_rt", 2, 16), ("r_sram_off", 2, 22), ("r_sram_off0", 2, 1),
    ("r_sram_ck", 2, 32), ("r_sram_ck0", 2, 0), ("r_sram_clear", 2, 0),
    ("r_sram_rom0", 2, 0x4C),   # source in ROM bank $00 (header title) saved byte for byte
    ("r_obj_type64", 2, 0),     # objNew refuses a type past OB_TYPE_MAX
    ("r_obj_oob_cobj", 2, 0),   # a slot index past the pool: objCollidObj says no contact
    ("r_obj_oob_idx", 2, 1),    # ...and objCollidMap1D/objUpdateXY on it left the free list alone
    # L2c: IRQ path — one V-timer IRQ per waited frame, none while disabled,
    # the default handler after irqClear() acknowledges without counting
    ("r_irq_a", 2, 10), ("r_irq_b", 2, 10), ("r_irq_c", 2, 12), ("r_irq_d", 2, 12),
    # object engine (2026-09-18): the workspace is owner-tracked, so a callback
    # that peeks at another object no longer overwrites itself with it; and a
    # type with no registered callback is skipped instead of jumping to $00:0000
    ("r_obj_alive", 2, 0xA11E),   # objUpdateAll returned at all
    ("r_obj_calls", 2, 1),        # the registered callback ran once
    ("r_obj_type",  2, 0),        # the peeker is still itself (was: a copy, type 1)
    ("r_obj_edit",  2, 0x1234),   # its pre-peek edit survived
    ("r_obj_other", 2, 0x0BAD),   # the object it looked at is untouched
    ("r_obj_fr_off", 2, 0x0300),  # objCollidMap1D: no friction unless opted in
    ("r_obj_fr_x",   2, 0x0200),  # objInitFriction1D(0x100): xvel decelerates
    ("r_obj_fr_y",   2, 0),       # ...and a small yvel clamps at zero, no sign flip
    ("r_obj_pool",   2, 80),      # objKillAll returns the WHOLE pool (was 79: a slot leaked)
    ("r_ease",         2, 0xC040),  # easeInQuad(128) = 64, easeOutQuad(128) = 192
    ("r_bright_get",   2, 7),       # getBrightness() reads what setBrightness() set
    ("r_mosaic_init",  2, 0),       # mosaicInit() clears the size
    ("r_scope_hold",   2, 30),      # scopeSetHoldDelay() writes the crt0 word
    ("r_obj_curid",    2, 1),     # D4: objGetCurrentId() is objNew()'s handle
    ("r_obj_selfkill", 2, 0),     # D4: objKillCurrent() in its update -> stale handle
    # coverage lot B (2026-09-19): the public functions nothing executed
    ("r_fix_abs_n",    2, 0x0300), ("r_fix_abs_p",    2, 0x0200),
    ("r_fix_clamp_lo", 2, 0xFF00), ("r_fix_clamp_hi", 2, 0x0100), ("r_fix_clamp_in", 2, 0x0080),
    ("r_fix_sqrt",     2, 0x0400),
    # atan2_8: four axes, the diagonal, and a mid-LUT value (26.57 deg = 18.9 -> 19)
    ("r_atan_e", 2, 0), ("r_atan_s", 2, 64), ("r_atan_w", 2, 128), ("r_atan_n", 2, 192),
    ("r_atan_se", 2, 32), ("r_atan_lut", 2, 19),
    ("r_bg_sx",        2, 300),    ("r_bg_sy",        2, 77),     ("r_bg_init",      2, 0),
    ("r_text_x",       2, 2),      ("r_text_flush",   2, 1),      ("r_frame_reset",  2, 0),
    ("r_mouse",        2, 0),      ("r_mouse_sens",   2, 0),     # no mouse: the NMI never applies the request...
    ("mouseRequestChangeSensitivity", 1, 0x82),                  # ...but mouseSetSensitivity(0, HIGH) recorded it
    ("r_scope",        2, 0), ("r_scope_names", 2, 1),      ("r_scope_delay",  2, 7),
    ("r_obj_grav",     2, 0x0040), ("r_obj_air", 2, 0), ("r_obj_stand", 2, 0xFF00), ("r_obj_refresh",  2, 2),      # both objects are on screen
    ("r_obj_cobj",     2, 1), ("r_obj_cobj_h", 2, 0x0100),      ("r_obj_cobj_no",  2, 0),
    ("r_mosaic",       2, 15),    ("r_cm_layers", 2, 1),
    # bank-byte chantier (2026-09-20): data outside bank $00, asymmetric values
    ("r_bank_irq",     2, 4),      # plain irqSet reached a handler in banks 7-1
    ("r_bank_sram",    2, 16),     # const template saved and read back intact
    ("r_bank_ck",      2, 0x10),   # sramChecksum read the ROM bytes, not WRAM
    # sram bounds: capacity from the ROM header's SRAMSIZE byte (8 KB here); a refusal copies nothing
    ("r_sram_edge", 2, 0), ("r_sram_range", 2, 1), ("r_sram_kept", 2, 8),
    ("r_sram_ldrange", 2, 0x5A01), ("r_sram_wrap", 2, 1),
    # const Rect in an asset bank, read far through the now-const parameters
    ("r_crect_hit", 2, 1), ("r_crect_miss", 2, 0), ("r_crect_cx", 2, 18), ("r_crect_cy", 2, 24),
    ("r_crect_bk", 2, 1),          # premise: the const Rect is outside bank $00
    # functions that could not report failure (API audit 3.5)
    ("r_getptr_live", 2, 2), ("r_getptr_stale", 2, 0),
    ("r_scene_push", 2, 8), ("r_scene_full", 2, 0), ("r_scene_pop", 2, 1),
    ("r_f32div_zero",  2, 0),      # fix32Div by zero: 0 like the rest of the family (was 0xFFFFFFFF)
    ("r_bank_irq_bk",  2, 1),      # premise: the handler really is outside bank $00
    ("r_bank_tpl_bk",  2, 1),      # premise: so is the const template
    # audio error returns (API audit 3.5, 2026-09-21): they used to be swallowed
    ("r_apu_boot_again", 2, 1),  # 2026-10-03: apuWaitBoot is bounded; 1 = no IPL
    ("r_aud_init", 2, 0), ("r_aud_badvoice", 2, 2), ("r_aud_badstop", 2, 2), ("r_aud_vset_bad", 2, 2),
    ("r_aud_setvol", 2, 0), ("r_aud_noplay", 2, 0xFF),
    ("r_aud_on", 2, 6), ("r_aud_on_bad", 2, 0xFF), ("r_aud_on_rr", 2, 1),   # audioPlaySampleOn: the caller picks the voice
    # types: fixLerp's t is a u16 so 1.0 is reachable; sprite ids are u16 so the range check sees 256
    ("r_lerp_t256", 2, 9472), ("r_lerp_t300", 2, 9472), ("r_oam_id256", 2, 0x4321),
    ("r_lerp_wide", 2, 0),       # 2026-10-03: b - a over 17 bits (was 0x8000, -128.0)
    ("r_hide_x", 2, 1),          # 2026-10-03: hidden at X = 257, not 256
    ("r_rng_boot_moved", 2, 1),  # 2026-10-03: the boot seed is latched H/V, not the $8001 of unlatched counters
    # coverage lot C (2026-09-20)
    ("r_aud_v0_live",  2, 1),      ("r_aud_v0_stop",  2, 0),
    ("r_aud_v1_live",  2, 1),      ("r_aud_all_stop", 2, 0),
    ("r_aud_unload",   2, 3),      ("r_aud_unfree",   2, 0xDC00),
    ("r_meta_style",   2, 22),     ("r_meta_plain",   2, 0x6C64),
    ("r_meta_flipx",   2, 0x646C), ("r_meta_flipattr", 2, 0x40),
    ("r_meta_piece32", 2, 42),     # the piece size comes from the style, not from "large = 16"
    ("r_meta_n",       2, 12),     ("oam_dyn_sprite_size.sprite_dynamic_dispatch", 1, 16),
    ("r_meta_edge",    2, 2),      ("r_meta_attr",    2, 0x2B00),   # the draw in assembly (2026-10-12)
    ("r_meta_xhi",     2, 0x03FE), ("r_meta_flipy",   2, 0x8042),
    ("r_meta_full",    2, 0x7F80),
    # fixed32: the asm sine and the C expression the header says is miscompiled
    ("r_f32sin_asm", 4, 0xFFFF0000),   # fix32Sin(192) = -1.0 in 16.16
    ("r_f32sin_c",   4, 0xFFFF0000),   # the same, computed in C
    # input: an idle connected pad must read as connected. padIsConnected()
    # rejected $0000 as well as $FFFF until 2026-09-18, so a pad with nothing
    # pressed — almost every frame — reported unplugged.
    ("r_pad_conn",  2, 1),      # TRUE = 1 since 2026-09-22 (was 0xFF)
    ("r_pad_idle",  2, 0),      # nothing pressed
    ("r_pad_conn1", 2, 1),      # port 2 holds a pad too (luna's default)
    ("r_pad_conn4", 2, 0),      # multitap slot: nothing can fill it, so FALSE
    ("r_pad_oob",   2, 0),      # out of range
    # L2c: console — HVBJOY bit 7 right after WaitForVBlank, then clear.
    # tile: an encoder written from the planar layout (_tile_ref below), and
    # one hand-derived vector that does not go through it
    ("r_tile2", 16, None), ("r_tile4", 32, None), ("r_tile8", 64, None),
    ("r_tile4_dot", 32, 0x80 | (0x80 << (8 * 16))),
    # tileBlitGlyph2bpp (2026-10-12): 32 cases against a C reference in the
    # ROM (every shift, four row shapes, a right tile on half of them), and
    # one (shift 3, glyph row 1 onto tile row 2, 5 rows, no right tile: the
    # right half of the pin is the untouched prefill) pinned by _glyph_ref below
    ("r_glyph_ok", 2, 32), ("r_glyph_pin", 32, None),
    # string module (2026-10-09): 24 words, in main.c's order — memcpy ROM->FAR
    # and FAR->plain, memmove both ways, memset (7 bytes, then 0), strlen,
    # strcpy, strcmp (0, -1, 1, -'C', 0xF0 - 0x10), strncpy (padded, then cut)
    ("r_str", 48, sum(w << (16 * i) for i, w in enumerate([
        0x01EE, 0xEE0D, 1,  0x0C01, 0,  0x0800, 0x0C02,  0x0A03, 8,
        0x0A5A, 0x005A,  5, 0,  ord("O"), 1,
        0, 0xFFFF, 1, (-ord("C")) & 0xFFFF, 0xE0,
        ord("I"), 0x7E00, ord("D") | 0x7E00,  0x5712]))),
    # oamGetX / oamGetY: (300, 100), (0, 0), a hidden sprite (257, 240), an invalid id (0, 0)
    # oamHideRange: the same bytes as a loop of oamHide in nine cases, then oam_max_id 127
    ("r_hrange", 24, 127 << 176),
    ("r_setattr", 16, 77 << 112),   # oamSetAttr = oamSet on six sprites (0 bytes differ), id 128 refused, oam_max_id 77
    ("r_oamget", 16, sum(w << (16 * i) for i, w in enumerate([300, 100, 0, 0, 257, 240, 0, 0x0A00]))),
    # the setters in assembly since 2026-10-09: x and size bits of four
    # neighbours, ids that are not sprites, the dirty flag, scroll of a layer
    # that does not exist, the pad macros and the functions behind them
    ("r_fast", 26, sum(w << (16 * i) for i, w in enumerate([
        40, 20, 511, 0x5A, 0 | (7 << 8), 0x5555, 1,
        0x1234 ^ 0x0567, 0x1234, 0x9942, 0, 0, 0xFA57]))),
    # oamPlaceWorld (issue #165): the four edges, partial visibility on the
    # left and at the top, the high-table bits of neighbours, visible[], the
    # dirty flag, a batch cut at sprite 127
    ("r_world", 24, sum(w << (16 * i) for i, w in enumerate([
        0x0000, 0x0AE1, 0xDFFF, 0xE164, 0xF001, 0x3313, 0x5145, 0x0154,
        75, 0x0101, 0x0101, 0x0165]))),
    # oamPlaceWorld with `order`: a reversal (slot 7 shows sprite 0, slot 0
    # sprite 7), visible[] by sprite, then order bytes out of range
    ("r_worldo", 16, sum(w << (16 * i) for i, w in enumerate([
        0x0000, 0x0AE1, 0xDFFF, 0x3313, 0xF001, 75, 0x3F, 0x0167]))),
    # oamPlaceWorld with `big` (sizes 16 and 32 in one order): the whole
    # region against the fixture's C model (0 bytes differ), with and without
    # order, and pinned by hand: entry 91 at x = -31, the high-table bytes
    # (ninth and size bits; hidden slots small), visible[] by sprite, sprite 2
    # named by no slot left untouched, an old static batch with big == 0
    ("r_worldm", 16, sum(w << (16 * i) for i, w in enumerate([
        0, 0x0AE1, 0x2DC0, 0xBB59, 0, 0x8650, 0xBB37, 0x0168]))),
    # oamSetBatch: x/y only keeps tile, attr and size bits; the ninth bit set
    # and cleared; tile and attr from an unaligned id; one pointer only; cut at
    # 127; count 0 and a bad id write nothing
    ("r_batch", 22, sum(w << (16 * i) for i, w in enumerate([
        0x050A, 0x062C, 0x07FF, 0x08FF, 0xBBAA, 0x01FE, 0xAAAA, 0x7F, 7, 3, 3]))),
    # the screen-on check of the DMA routines: one transfer in active display with the
    # screen on is counted (and fires WDM $02), screen off and VBlank are not
    ("r_dmachk", 8, sum(w << (16 * i) for i, w in enumerate([1, 0, 0, 0x0D4A]))),
    # the end check: started in VBlank, screen on — a 0xF000-byte fill runs out
    # of VBlank (1, its two passes count once), screen off (0), 2 KB fits (0),
    # a 32 KB copy runs out (1), 4 KB fits (0), Mode 7's two 16 KB passes (1)
    ("r_dmaend", 14, sum(w << (16 * i) for i, w in enumerate([1, 0, 0, 1, 0, 1, 0x0E4D]))),
    # a refused audio call is counted: +1, code 2 (AUDIO_ERR_INVALID_ID)
    ("r_audtrip", 4, 0x0201 | (0x0A02 << 16)),
    # a computed BG address the register cannot hold: 2 counted, none for aligned ones
    ("r_bgaddr", 4, 2 | ((0x0A02) << 16)),
    # the VRAM upload queue: 3 entries noted, none after the flush, 32 free
    ("r_vq", 8, 3 | (0 << 16) | (40 << 32) | (0x0A51 << 48)),   # free: VRAM_QUEUE_MAX := 40 in the Makefile
    ("r_vqcap", 2, 40),
    # vramQueuePushWithin: fits exactly (1, count 1; cost 252), does not fit (0, count 1; no refusal
    # counted), full queue (0, count 40), the sum cannot wrap (0, cost kept: $FFF0 << 4 = $FF00 in 16 bits)
    ("r_vqw", 12, sum(w << (16 * i) for i, w in enumerate([0x0101, 0x00FC, 0x0100, 0x0000, 0x2800, 0xFF00]))),
    # vramQueuePushSpriteWithin: a 16x16 frame at a budget of exactly 288 (1, two strips; cost 288,
    # strips 512 bytes / 256 words apart), one byte short (0, count 2; no refusal counted), the
    # strips do not both fit (0, count 39), a sum past $FFFF (0, cost kept), a 32x32 frame at
    # exactly 832 (1, four strips), under 8 pixels (0, nothing noted, no refusal)
    ("r_vqsw", 18, sum(w << (16 * i) for i, w in enumerate(
        [0x0201, 0x0120, 0x0200, 0x0000, 0x2700, 0x0000, 0x0000, 0x0401, 0x0000]))),
    ("r_vqref", 4, 2 | (3 << 16)),   # refusals counted, ignored return values or not
    # vramQueuePushSprite: a 16x16 frame is two strips 512 bytes and 256 words
    # apart; refused under 8 pixels and when the strips do not all fit
    ("r_vqs", 16, sum(w << (16 * i) for i, w in enumerate([1, 2, 512, 0x6500, 64 | (0x80 << 8), 0, 0, 38]))),
    # vramQueueCost: bytes + 96 an entry (300 for 8 + 0 + 4 bytes, 320 for
    # a 16x16 frame), 0 after a flush, $FFFF rather than a wrap three ways
    ("r_vqc", 16, sum(w << (16 * i) for i, w in enumerate([252, 0, 288, 0xFFFF, 0, 0xFFFF, 0xFFFF, 0]))),
    # vramQueueFlushUntil: none before line 0, then the first of three, the
    # two left moved to the head in order with their costs, then both
    ("r_vqu", 16, sum(w << (16 * i) for i, w in enumerate([3, 2, 0x6610, 0x6600, 0x8000, 0x8058, 0, 0]))),
    ("r_mapwalk",  2, 49),       # the map walk ran its 49 steps (VRAM checked by map_window_fails)
    # dmaTransfer: channel 7, a ROM source outside bank $00, 300 bytes to the WRAM port; channel 3 in
    # fixed-source mode (4 x byte 5); channel 8 refused (16 sentinels left); the channels' own registers
    ("r_dmat", 16, _words([0, 0x43FC, 0x2670, 0xEE26, 16, 1, 0x8008, 300])),
    ("r_done",     2, 0xBEEF),
]


def _tile_ref(pairs: int) -> int:
    """SNES planar tile of the fixture's pattern (pixel i = i*37 + 11):
    per plane pair, per row, the low plane's byte then the high one's."""
    px = [(i * 37 + 11) & 0xFF for i in range(64)]
    out = bytearray()
    for p in range(pairs):
        for r in range(8):
            lo = hi = 0
            for c in range(8):
                v = px[r * 8 + c]
                if (v >> (2 * p)) & 1:
                    lo |= 0x80 >> c
                if (v >> (2 * p + 1)) & 1:
                    hi |= 0x80 >> c
            out += bytes([lo, hi])
    return int.from_bytes(out, "little")


def _glyph_ref() -> int:
    """tileBlitGlyph2bpp's pinned case: glyph byte i = i*37 + 11, the tile
    prefilled with (i*13) & 0x5A and its right tile with (i*7) & 0xA5, rows
    1-5 of the glyph ORed onto rows 2-6 of the tile shifted right by 3; no
    right tile is passed, so its 16 bytes stay the prefill."""
    g = [(i * 37 + 11) & 0xFF for i in range(16)]
    t = bytearray((i * 13) & 0x5A for i in range(16))
    r = bytearray((i * 7) & 0xA5 for i in range(16))
    for k in range(5):
        p0, p1 = g[(1 + k) * 2], g[(1 + k) * 2 + 1]
        o = (2 + k) * 2
        t[o] |= p0 >> 3
        t[o + 1] |= p1 >> 3
    return int.from_bytes(bytes(t) + bytes(r), "little")


CASES = [(n, w, {"r_tile2": _tile_ref(1), "r_tile4": _tile_ref(2),
                 "r_tile8": _tile_ref(4), "r_glyph_pin": _glyph_ref()}.get(n, v) if v is None else v)
         for n, w, v in CASES]

# Region getters: NTSC by default (the header's country byte), PAL under
# `--region pal` (luna --force-region). Same ROM, same asserts otherwise.
REGION_CASES = {
    "ntsc": [("r_region", 2, 0), ("r_ispal", 2, 0)],
    "pal":  [("r_region", 2, 1), ("r_ispal", 2, 1)],
}

# Window module: the PPU registers luna reports in `luna state` JSON (ppu.*)
# after the windowSplit(100) / windowCentered(WINDOW_2, 64) tail of main.c.
PPU_CASES = [
    ("windows", [0, 99, 96, 159]),  # WH0..WH3
    ("w12sel", 0x03),   # W1 on BG1, inverted
    ("w34sel", 0x08),   # W2 on BG3
    ("wobjsel", 0x02),  # W1 on OBJ; W2/MATH enabled then disabled
    ("wbglog", 0x08),   # BG2 XOR
    ("wobjlog", 0x01),  # OBJ AND
    ("tmw", 0x11),      # main mask BG1 | OBJ
    ("tsw", 0x04),      # sub mask BG3
    # coverage lot B (2026-09-19). Dotted keys step into the JSON.
    ("mosaic", 0xF1),               # mosaicSetSize(20) clamped to 15; SetLayers(BG1) replaced BG2
    ("setini", 0x06),               # OBJ interlace + overscan on, pseudo-hires set then cleared
    ("cgadsub", 0x41),              # colorMathTransparency50(BG1): half + BG1, add
    ("cgwsel", 0x12),               # colorMathSetCondition(INSIDE): bits 5-4 = 01; bit 1: sub-screen source
    ("coldata_r", 10), ("coldata_g", 10), ("coldata_b", 20),   # SetBrightness(10) then SetChannel(BLUE, 20)
    ("bgs.1.h_scroll", 300), ("bgs.1.v_scroll", 76),   # bgSetScrollX/Y(1, 300, 77): VOFS = y - 1
    ("cgram.250", 0x001F), ("cgram.251", 0x03E0),      # dmaCopyCGram at colour 250: red, green
    ("cgram.254", 0x7C00), ("cgram.255", 0x7FFF),      # dmaTransfer to CGDATA: blue, white
    ("oam_full.14", 0xAB), ("oam_full.15", 0x01),       # oamSetTile(3, 0x1AB) + dmaCopyOam
    # bank-byte chantier: dmaCopyOam from a const (ROM) table
    ("oam_full.0", 0x4D), ("oam_full.1", 0x58), ("oam_full.2", 0x5A), ("oam_full.3", 0x31),
    ("oam_full.4", 0x21), ("oam_full.5", 0x43), ("oam_full.6", 0x65), ("oam_full.7", 0x07),
    # lot C: oamDrawMetasprite(10, x=100, y=50, OBJ_FLIPX, 16-pixel style): item dx=0 -> 108, dx=8 -> 100;
    # bit 6 of the attribute byte is the H-flip the mirror set
    ("oam_full.40", 108), ("oam_full.41", 50), ("oam_full.44", 100), ("oam_full.45", 50),   # OAM Y = y
    ("oam_full.43", 0x40),
]

# VRAM bytes written by bgInitTileSetData (16 at word 0x6000) and
# dmaCopyVram (16 more at word 0x6008): the fixture's lotb_vram pattern.
VRAM_CASES = [
    (0xC000, bytes([0x11, 0x22, 0x33, 0x44, 0x55, 0x66, 0x77, 0x88,
                    0x99, 0xAA, 0xBB, 0xCC, 0xDD, 0xEE, 0xFF, 0x10,
                    0x20, 0x30, 0x40, 0x50, 0x60, 0x70, 0x80, 0x90,
                    0xA0, 0xB0, 0xC0, 0xD0, 0xE0, 0xF0, 0x01, 0x02])),
    # dmaFillVRAM(0x1234, word 0x6100, 8 bytes): a word fill (was 34 34 34 34 ...)
    (0xC200, bytes([0x34, 0x12] * 4)),
    # vramQueueFlush: a row of 8 bytes at word $6200, then a column of two
    # words at $6240 and $6260 (32 words on); the 0-byte entry at $6300 wrote
    # nothing
    (0xC400, bytes([0x11, 0x22, 0x33, 0x44, 0x55, 0x66, 0x77, 0x88])),
    (0xC480, bytes([0x99, 0xAA])),
    (0xC4C0, bytes([0xBB, 0xCC])),
    (0xC600, bytes([0x00] * 8)),
    # vramQueuePushSprite + flush: the two strips of a 16x16 frame
    (0xC800, bytes([0xA1])), (0xC83F, bytes([0xA2])),
    (0xCA00, bytes([0xB1])), (0xCA3F, bytes([0xB2])),
    # vramQueueFlushUntil: word $6600 got the first entry, then the third
    # (FIFO: the second push to an address lands last); $6610 the second
    (0xCC00, bytes([0x20, 0x30, 0x40, 0x50, 0x60, 0x70, 0x80, 0x90])),
    (0xCC20, bytes([0x99, 0xAA, 0xBB, 0xCC, 0xDD, 0xEE, 0xFF, 0x10])),
]


def map_window_fails(vram: bytes) -> int:
    """Every tilemap word of the visible window (33 columns x 29 rows) the map
    engine must have streamed: entry e of map cell (r, c) gives
    metatile[e & 0x3FF] | (e & 0xC000), at word $6800 + page * $400 +
    (r % 32) * 32 + c % 32 of the 64 x 32 tilemap, page = (c % 64) // 32."""
    c0, r0 = MAPWALK_END
    bad = []
    for r in range(r0, r0 + 29):
        for c in range(c0, c0 + 33):
            e = mapgen_entry(r * MAPGEN_W + c)
            want = mapgen_tile(e & 0x3FF) | (e & 0xC000)
            word = 0x6800 + ((c % 64) // 32) * 0x400 + (r % 32) * 32 + c % 32
            got = vram[2 * word] | (vram[2 * word + 1] << 8)
            if got != want:
                bad.append(f"({c},{r}) {got:04x}!={want:04x}")
    if bad:
        print(f"  FAIL  map window: {len(bad)} of {33 * 29} words wrong, first {bad[:4]}")
    else:
        print(f"  PASS  map window: the {33 * 29} tilemap words streamed by the walk")
    return 1 if bad else 0


# Expected-fail vectors: real, minimally-pinned compiler bugs. A FAIL here is
# the known baseline; an unexpected PASS (XPASS) means the compiler got fixed —
# promote the vector out. Pattern copied from test_a6_farptr.py.
#
# r_rmw_u8 lived here until opensnes#99 was fixed (qbe w65816 emit: the byte
# load's indirect path now emits rep #$20 before the 16-bit address reload,
# so a preceding byte store no longer corrupts the pointer's high byte). It
# is now a normal passing vector below — the reproducer stays as a permanent
# regression pin.
KNOWN_FAIL = set()

# padIsConnected() with a port unplugged lives in the luna test manifests
# input_pad_unplugged_port{1,2}.toml (port keys, luna v1.28.0).


def le_bytes(value: int, width: int) -> str:
    return "".join(f"{(value >> (8 * i)) & 0xFF:02X}" for i in range(width))


def ppu_state(luna: str, region: str) -> dict:
    cmd = [luna, "state", "-n", str(STEPS), "--out", "-", *region_args(region), str(ROM)]
    proc = subprocess.run(cmd, capture_output=True, text=True, timeout=300, check=True)
    return json.loads(proc.stdout)["ppu"]


def region_args(region: str) -> list[str]:
    return ["--force-region", region] if region != "ntsc" else []


def run(region: str = "ntsc") -> int:
    if not ROM.is_file():
        sys.exit(f"ROM missing: {ROM} (run `make` first)")
    luna = find_luna()
    fails = 0
    extra = region_args(region)
    if region != "ntsc":
        print(f"  (luna --force-region {region})")
    for name, width, want in CASES + REGION_CASES[region]:
        # luna resolves the symbol name itself (v1.7.0, auto-detected .sym)
        ok, detail = assert_mem(luna, ROM, STEPS, [(name, le_bytes(want, width))], extra=extra)
        if name in KNOWN_FAIL:
            if ok:
                print(f"  XPASS {name} == 0x{want:0{width*2}X}  <- fixed! promote out of KNOWN_FAIL")
                fails += 1
            else:
                print(f"  XFAIL {name} (known compiler bug, see KNOWN_FAIL)")
        elif ok:
            print(f"  PASS  {name} == 0x{want:0{width*2}X}")
        else:
            print(f"  FAIL  {name} == 0x{want:0{width*2}X}  [{detail}]")
            fails += 1
    ppu = ppu_state(luna, region)
    for field, want in PPU_CASES:
        got = ppu
        for step in field.split("."):
            try:
                got = got[int(step)] if isinstance(got, list) else got.get(step)
            except (IndexError, ValueError, AttributeError):
                got = None
                break
        if got == want:
            print(f"  PASS  ppu.{field} == {want}")
        else:
            print(f"  FAIL  ppu.{field} == {want}  [luna reports {got}]")
            fails += 1
    vram = dump_vram(luna, ROM, STEPS)
    for addr, want in VRAM_CASES:
        got = vram[addr:addr + len(want)]
        if got == want:
            print(f"  PASS  vram[{addr:#06x}..+{len(want)}] == pattern")
        else:
            print(f"  FAIL  vram[{addr:#06x}..+{len(want)}] == pattern  [got {got.hex()}]")
            fails += 1
    fails += map_window_fails(vram)
    total = (len(CASES) + len(REGION_CASES[region])
             + len(PPU_CASES) + len(VRAM_CASES) + 1)
    print(f"\nLib runtime assertions ({region}): {total - fails}/{total} ok")
    return 1 if fails else 0


if __name__ == "__main__":
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--region", choices=("ntsc", "pal"), default="ntsc",
                    help="video standard forced on luna (default: the ROM header, NTSC)")
    sys.exit(run(ap.parse_args().region))
