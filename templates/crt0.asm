;==============================================================================
; OpenSNES CRT0 - Universal Startup Code
;==============================================================================
;
; This file initializes the SNES hardware and C runtime before calling main().
;
; Execution flow:
;   1. Reset vector jumps to Start
;   2. Switch to 65816 native mode, set up stack
;   3. Initialize all PPU and CPU registers
;   4. Enable NMI (VBlank interrupt)
;   5. Call main()
;
; Author: OpenSNES Team
; License: MIT
;
;==============================================================================

;==============================================================================
; WLA-DX Section Types Used in This File
;==============================================================================
;
; FORCE    - Section placed at an exact address. The ORGA directive specifies
;            the absolute address. Content MUST fit exactly. Used for hardware
;            requirements like compiler registers at $0000 and OAM buffer at
;            $7E:0300 (avoiding WRAM mirror overlap).
;
; SEMIFREE - Section placed after a specified ORG within the bank, but the
;            linker can move it if needed. Good for startup code that needs
;            to be in bank 0 but doesn't need a specific address.
;
; SUPERFREE - Section can be placed in ANY bank with available space. Used
;             for library code and data that doesn't need specific placement.
;             The linker optimizes placement automatically.
;
; RAMSECTION - Allocates RAM without generating ROM data. Combined with
;              ORGA FORCE for precise placement or without for automatic.
;
; For more details, see .claude/WLA-DX.md
;==============================================================================

; Include ROM header (memory map, vectors)
.include "project_hdr.asm"

; LoROM and HiROM address their code in a mirror (.BASE $80 in memmap.inc and
; hdr.asm, .BASE $C0 for HiROM), the one FastROM speeds up. The vectors enter
; in bank $00, so Start and NmiHandler jump to the mirror first: from then on
; the program counter is the address of the labels, with or without FastROM
; (a profile or a coverage set folds the PC onto those labels). SA-1 and
; Super FX keep their code at bank $00 and need no jump.
.ifndef SA1
.ifndef SUPERFX
.define CODE_IN_MIRROR
.endif
.endif

;------------------------------------------------------------------------------
; Compiler Imaginary Registers
;------------------------------------------------------------------------------
; 816-tcc uses these addresses for intermediate calculations.
; They MUST be at $00:0000 for the compiler to work correctly.
;------------------------------------------------------------------------------

.RAMSECTION ".registers" BANK 0 SLOT 1 ORGA 0 FORCE
    tcc__r0     dsb 2
    tcc__r0h    dsb 2
    tcc__r1     dsb 2
    tcc__r1h    dsb 2
    tcc__r2     dsb 2
    tcc__r2h    dsb 2
    tcc__r3     dsb 2
    tcc__r3h    dsb 2
    tcc__r4     dsb 2
    tcc__r4h    dsb 2
    tcc__r5     dsb 2
    tcc__r5h    dsb 2
    tcc__r9     dsb 2
    tcc__r9h    dsb 2
    tcc__r10    dsb 2
    tcc__r10h   dsb 2
    ; Kl (32-bit) return-value high half. Callee writes here before rtl;
    ; caller reads it immediately after the call. Mirrors the mul32_hi /
    ; div32_qh pattern but for arbitrary C functions returning s32/u32.
    ; Added 2026-05-21 to fix the incomplete Kl return convention.
    tcc__retval_hi  dsb 2
    ; VBlank callback (must be in direct page for JML [nmi_callback] to work)
    nmi_callback    dsb 4   ; 24-bit function pointer + padding (PVSnesLib compatible)
    nmi_has_callback dsb 1  ; 0 = default no-op, 1 = user callback active
    ; Dynamic sprite engine NMI flush hook (24-bit fn ptr + 1-byte padding).
    ; Defaults to DefaultDynamicFlush (no-op rtl) so non-dynamic-engine ROMs
    ; pay nothing. oamInitDynamicSprite repoints it at oamDynamicNmiFlush
    ; which calls oamInitDynamicSpriteEndFrame + oamVramQueueUpdate.
    dynamic_flush_hook dsb 4
    ; Init-time queue drain flag. When non-zero, oamDynamicNmiFlush skips the
    ; end-frame "hide stale sprites" step and only flushes the VRAM tile
    ; queue — used by oamDynamicDrainQueue to drain a >7-entry init queue
    ; across multiple VBlanks without the end-frame logic concluding that
    ; just-drawn sprites need hiding (see memory note on the 0/old-counter
    ; race that broke B.5 the first time around).
    oam_dynamic_draining dsb 1
    ; Frame-pointer slot for large-frame functions (chantier A6.8).
    ; The 65816's `lda <off>,s` addressing mode caps offsets at 8 bits
    ; (0-255). Functions with framesize > 255 cannot reach all their
    ; locals/params via direct stack-relative — the assembler rejects the
    ; emission. The compiler's prologue for such functions stores SP into
    ; tcc__fp (low 16 of address; high byte stays 0 from the WRAM
    ; zero-init that runs at boot), and stack accesses lower to
    ; `ldy.w #N; lda [tcc__fp],y` (24-bit indirect, ignores DBR — works
    ; even when lib code temporarily sets DBR != 0). 4 bytes total
    ; (low 16 + bank byte + 1 alignment), 16-bit aligned.
    tcc__fp     dsb 4
    ; Hardware IRQ vector (H/V timer). IrqHandler does JML [irq_callback],
    ; so this must live in bank $00 direct page like nmi_callback. Points
    ; at DefaultIrqHandler (ack+rti) until irqSet() repoints it. Appended
    ; at the end of the enum — PVSnesLib-compatible offsets above untouched.
    irq_callback dsb 4  ; 24-bit handler pointer + padding
.ENDS

;------------------------------------------------------------------------------
; The frame of a leaf C function (since 2026-10-09)
;------------------------------------------------------------------------------
; A function that calls nothing and needs at most 20 words keeps its
; temporaries here instead of on the stack (compiler/qbe/w65816/emit.c,
; dp_frame). At $0080: $0040-$007F is SNESMOD's direct-page block
; (lib/source/snesmod.asm, .snesmod_zp), and .registers above must stay
; below $40. Direct-page relative, so the NMI handler's own page gives the
; code it runs its own copy: tcc__nmi_registers below MUST cover $80-$A7.
; 40 bytes since 2026-11-13 (32 before): DPF_WORDS in emit.c is 20.
;------------------------------------------------------------------------------
.RAMSECTION ".leaf_frame" BANK 0 SLOT 1 ORGA $80 FORCE
    tcc__lf      dsb 40
.ENDS

;------------------------------------------------------------------------------
; NMI Handler Registers (separate direct page for VBlank callback)
;------------------------------------------------------------------------------
; PVSnesLib-style DP isolation: NMI sets D = tcc__nmi_registers (page-aligned).
; The C callback's dp-relative instructions (lda.b tcc__r0, etc.) automatically
; access this area instead of the main thread's registers. Zero-cost isolation —
; no save/restore of compiler registers needed (~260 cycle savings).
;
; MUST be page-aligned ($XX00) to avoid 65816 DP cycle penalty.
; MUST cover .registers AND tcc__lf at $80-$A7 (168 bytes since 2026-11-13,
; 160 from 2026-10-09, 48 before): a leaf C function called from the NMI callback keeps its frame at
; tcc__lf relative to this page.
;------------------------------------------------------------------------------

.RAMSECTION ".nmi_registers" BANK 0 SLOT 1 ALIGN $0100
    tcc__nmi_registers dsb 168  ; the main direct page's layout, up to the end of tcc__lf ($A8)
.ENDS

;------------------------------------------------------------------------------
; System Variables
;------------------------------------------------------------------------------

.ifdef SUPERFX
;------------------------------------------------------------------------------
; Super FX: the interrupt vectors live in WRAM at $0100-$010F
;
; While the GSU owns the Game Pak ROM (SCMR RON = 1) the 65816 cannot read
; it — not even its own interrupt vectors. The GSU answers a vector fetch
; with a DUMMY vector instead (Nintendo dev manual Book II §5.4.1, table
; 2-5-1): $FFE4 COP -> $0104, $FFE6 BRK -> $0100, $FFE8 ABORT -> $0100,
; $FFEA NMI -> $0108, $FFEE IRQ -> $010C. So a Super FX cartridge keeps a
; `JML` to each real handler at those four WRAM addresses, and the header's
; own vectors (hdr_superfx.asm) hold the same four values so the path is
; identical whether the GSU owns the bus or not. Installed at boot from the
; ROM table gsu_vector_stubs (hdr_superfx.asm) — chantier superfx-runtime,
; phase A, 2026-09-24.
;------------------------------------------------------------------------------
.RAMSECTION ".gsu_vectors" BANK 0 SLOT 1 ORGA $0100 FORCE
    gsu_vec_brk     dsb 4   ; $0100: JML <BRK handler>   (also ABORT)
    gsu_vec_cop     dsb 4   ; $0104: JML <COP handler>
    gsu_vec_nmi     dsb 4   ; $0108: JML <NMI handler>
    gsu_vec_irq     dsb 4   ; $010C: JML <IRQ handler>
.ENDS

; Phase B (2026-09-25): the NMI must survive a GSU job. gsuLaunch sets
; gsu_owns_cart while the GSU holds the Game Pak bus; the NMI stub at $0108
; jumps to gsu_nmi_blob (below), which lives in the RAM code window (since
; 2026-09-29; a hand-copied blob before) and runs the ROM-free part of the
; VBlank work when the flag is set, falling through to the normal NmiHandler
; otherwise.
.RAMSECTION ".gsu_runtime" BANK 0 SLOT 1
    gsu_owns_cart   dsb 1   ; 1 while a GSU job holds the Game Pak bus
    gsu_stop_irqs   dsb 1   ; +1 per GSU IRQ on STOP acknowledged (wraps at 256)
.ENDS
.endif

.RAMSECTION ".system" BANK 0 SLOT 1
    vblank_flag     dsb 1   ; Handshake: set by WaitForVBlank, cleared by NMI
    oam_update_flag dsb 1   ; Set when OAM buffer needs transfer
    tilemap_update_flag dsb 1 ; Set when tilemap buffer needs DMA to VRAM
    tilemap_vram_addr dsb 2   ; VRAM word address for tilemap DMA target
    tilemap_src_addr dsb 2    ; 16-bit RAM address of tilemap buffer (bank $00)
    tilemap_dirty_lo dsb 2    ; first byte of the buffer written since the last flush ($FFFF: none)
    tilemap_dirty_hi dsb 2    ; one past the last
    frame_count     dsb 2   ; Frame counter (incremented by NMI handler)
    frame_count_svg dsb 2   ; Saved frame count
    lag_frame_counter dsb 2 ; Lag frame detection
    ; Input state (read in VBlank ISR like PVSnesLib)
    pad_keys        dsb 10  ; Current button state (5 pads × 16 bits)
    pad_keysold     dsb 10  ; Previous frame button state
    pad_keysdown    dsb 10  ; Buttons pressed this frame (edge detection)
    snes_mplay5     dsb 1   ; 1 if MultiPlayer5 adapter is connected
    ; The three device readers below are reached through these pointers,
    ; not by name (since 2026-10-09): a ROM that never arms a device does
    ; not link its reader (569 bytes for the three). Each is read only
    ; while the matching flag is set, and whoever sets the flag sets the
    ; pointer first: mouseInit() and scopeInit() do; snes_mplay5 has no
    ; such function (KNOWN_LIMITATIONS.md) — arm it by hand with both.
    mouse_reader    dsb 4   ; -> ReadMouse  (24-bit pointer + padding)
    scope_reader    dsb 4   ; -> ReadScope
    mplay5_reader   dsb 4   ; -> ScanMPlay5
    pad_present     dsb 2   ; [port]: 1 = a pad answered its 17th serial bit (padIsConnected)
    mp5read         dsb 1   ; Temporary for MultiPlayer5 plug detection
    bg_scroll_x     dsb 8   ; u16[4] BG1-4 horizontal scroll shadows
    bg_scroll_y     dsb 8   ; u16[4] BG1-4 vertical scroll shadows
    bg_scroll_dirty dsb 1   ; Bitmask: bit 0-3 = BG1-4 scroll dirty
    oam_max_id      dsb 1   ; Highest sprite ID written (for partial OAM DMA)
    ; Mouse state — PVSnesLib-compatible indexed layout
    ; All 2-byte arrays: [0]=port 1, [1]=port 2. Accessed with X=0 or X=1.
    mouse_con       dsb 1   ; bitmask: bit 0 = port 1 mouse, bit 1 = port 2 mouse
    mouse_x         dsb 2   ; X displacement per port (sign-magnitude)
    mouse_y         dsb 2   ; Y displacement per port (sign-magnitude)
    mouseConnect    dsb 2   ; Per-port connection flag (0=disconnected, 1=connected)
    mousePressed    dsb 2   ; Currently held buttons per port
    mousePreviousPressed dsb 2 ; Previous frame buttons per port
    mouseButton     dsb 2   ; Newly pressed buttons per port (edge detection)
    mouseSensitivity dsb 2  ; Current sensitivity per port (0-2)
    mouseRequestChangeSensitivity dsb 2 ; Deferred sensitivity command per port
    sa1_status      dsb 1   ; SA-1 boot status ($A5=OK, $00=not started/failed)
    superfx_status  dsb 1   ; SuperFX GSU version (0=not detected, non-zero=chip version)
    nmitimen_shadow dsb 1   ; Software copy of $4200 (write-only reg). ALL
                            ; NMITIMEN writes must go through this shadow so
                            ; nmiSet/irqEnable don't clobber each other's bits.
    in_nmi_ctx      dsb 1   ; $80 while a user NMI callback (nmiSet or
                            ; nmiSetLag) runs, 0 otherwise. The mul/div runtime
                            ; tests it and takes a software path there: the
                            ; hardware mul/div unit ($4202-$4217) is not
                            ; reentrant against a main-thread multiply the
                            ; NMI interrupted (#113). Bit 6 is set by
                            ; rt32_nmi_save once the callback has saved the
                            ; 32-bit runtime's result slots; the handler then
                            ; puts them back after the callback (Rt32NmiRestore).
                            ; Bit 7 so that `bit` tests it in one instruction.
                            ; (A second reason once given here — wrong results
                            ; during auto-joypad — was retired 2026-10-02: a
                            ; luna probe found none.)
    setini_shadow   dsb 1   ; Software copy of SETINI $2133 (write-only).
                            ; videoSetInterlace/ObjInterlace/Overscan/
                            ; PseudoHires compose their bits through it
                            ; (same pattern as nmitimen_shadow). Zeroed
                            ; by the WRAM clear at boot = reset state.
    bg3_opt         dsb 1   ; 1 while BGMODE is 2, 4 or 6 (set by setMode):
                            ; BG3 is then the offset-per-tile table, whose
                            ; rows BG3VOFS selects directly (snesdev-wiki,
                            ; Offset-per-tile), so the NMI writes its VOFS
                            ; raw instead of y - 1.
    ; Result slots of the 32-bit runtime (lib/source/mul32.asm, div32.asm):
    ; the helper returns its low half in A and leaves the rest here, which
    ; the compiled caller reads with `lda.l` right after the call. They live
    ; in crt0, not in the helpers' units, because the NMI handler must put
    ; them back after a callback that used the helpers: a lag frame's NMI
    ; can land between the helper's return and the caller's read, or inside
    ; the helper. 16 bytes in every ROM.
    mul32_hi        dsb 2   ; product, high 16
    div32_qh        dsb 2   ; quotient, high 16
    div32_rl        dsb 2   ; remainder, low 16
    div32_rh        dsb 2   ; remainder, high 16
    rt32_save       dsb 8   ; the main thread's four slots, saved by the
                            ; callback's first 32-bit call (rt32_nmi_save)
.ENDS

;------------------------------------------------------------------------------
; Lag-frame callback (nmiSetLag, since 2026-10-25)
;------------------------------------------------------------------------------
; Called by NmiHandler on a lag frame only (the main thread was not waiting),
; while nmi_has_lag_callback is set; nmiSetLag writes the pointer first. Its
; own section, for the reason .scope gives below.
;------------------------------------------------------------------------------

.RAMSECTION ".nmi_lag" BANK 0 SLOT 1
    nmi_lag_callback     dsb 4   ; 24-bit function pointer + padding
    nmi_has_lag_callback dsb 1   ; 0 = none (the WRAM clear at boot), 1 = set
.ENDS

;------------------------------------------------------------------------------
; Super Scope State Variables (port 2 only)
;------------------------------------------------------------------------------
; Separate RAMSECTION to avoid inflating ".system" (which must stay small
; enough for the linker to place variables like tilemap_src_addr within
; 8-bit direct page addressing range).
;------------------------------------------------------------------------------

.RAMSECTION ".scope" BANK 0 SLOT 1
    scope_con       dsb 1   ; 1 = Super Scope connected and active
    scope_sinceshot dsb 2   ; frames since last shot (u16)
    scope_shoth     dsb 2   ; H position, calibration-adjusted (u16)
    scope_shotv     dsb 2   ; V position, calibration-adjusted (u16)
    scope_shothraw  dsb 2   ; H position, raw from PPU (u16)
    scope_shotvraw  dsb 2   ; V position, raw from PPU (u16)
    scope_centerh   dsb 2   ; H calibration offset (s16)
    scope_centerv   dsb 2   ; V calibration offset (s16)
    scope_down      dsb 2   ; buttons currently held (u16)
    scope_now       dsb 2   ; buttons newly pressed this frame (u16)
    scope_held      dsb 2   ; buttons held past holddelay (u16)
    scope_last      dsb 2   ; previous frame button state (u16)
    scope_port2down dsb 2   ; raw auto-joypad port 2 (u16)
    scope_port2last dsb 2   ; previous frame raw port 2 (u16)
    scope_port2now  dsb 2   ; newly pressed raw port 2 (u16)
    scope_holddelay dsb 2   ; frames before hold triggers (u16, default 60)
    scope_repdelay  dsb 2   ; frames between repeat fires (u16, default 20)
    scope_tohold    dsb 2   ; countdown to hold (u16)
.ENDS

;------------------------------------------------------------------------------
; Reserved Bank $00 Region (WRAM Mirror Protection)
;------------------------------------------------------------------------------
; Bank $00 addresses $0000-$1FFF mirror Bank $7E's $0000-$1FFF.
; We reserve $0300-$051F in Bank $00 to prevent the linker from placing
; variables there, avoiding collision with Bank $7E's OAM buffer.
; Note: Dynamic sprite buffers ($0520+) are only used by advanced projects
; that typically manage their own memory layout.
;------------------------------------------------------------------------------

.RAMSECTION ".reserved_7e_mirror" BANK 0 SLOT 1 ORGA $0300 FORCE
    _reserved_7e_mirror dsb 544 ; Reserved: mirrors Bank $7E oamMemory
.ENDS

;------------------------------------------------------------------------------
; OAM Shadow Buffer
;------------------------------------------------------------------------------
; OAM is 544 bytes: 512 for main table (128 sprites × 4 bytes) + 32 for extra
; We use a RAM buffer and DMA transfer during VBlank for reliable updates.
;------------------------------------------------------------------------------

.RAMSECTION ".oam_buffer" BANK $7E SLOT 1 ORGA $0300 FORCE
    oamMemory       dsb 544 ; Shadow buffer for OAM ($7E:0300-$7E:051F)
.ENDS

;------------------------------------------------------------------------------
; Dynamic Sprite Engine RAM — now fully opt-in (moved out of crt0)
;------------------------------------------------------------------------------
; The dynamic sprite engine needs three WRAM blocks, ALL in Bank $00 SLOT 1
; ($0000-$1FFF) so C code (sta.l $0000,x, always bank $00) and ASM (DB=$7E via
; the WRAM mirror) both reach them:
;
;   - oambuffer          (2048 bytes) — per-sprite state
;   - oamQueueEntry      (768 bytes)  — VRAM upload queue
;   - dynamic sprite state (~26 bytes)
;
; ALL THREE now live in lib/source/sprite_dynamic.asm, so they are allocated
; ONLY when a project links `LIB_MODULES := ... sprite_dynamic ...`. crt0 used
; to reserve the 768-byte queue + state unconditionally, costing ~794 bytes of
; WRAM in every ROM — including games that never touch the dynamic engine and
; are already tight against the 8 KB WRAM ceiling (a silent stack-overflow
; hazard). Only oambuffer had been migrated; this completes it. crt0 itself
; never references these symbols (only sprite_dynamic{,_dispatch} do).
;------------------------------------------------------------------------------

;------------------------------------------------------------------------------
; ROM Setup
;------------------------------------------------------------------------------
; LoROM: Slot 0 starts at $8000, so .ORG 0 = address $8000
; HiROM: Slot 0 starts at $0000 (64KB banks), so .ORG $8000 = address $8000
;        Code must be at $8000+ to be accessible via bank $00 mirror.
;------------------------------------------------------------------------------

.BANK 0
.ifdef HIROM
.ORG $8000              ; HiROM: 64KB bank, place code at $8000+
.else
.ORG 0                  ; LoROM: Slot starts at $8000, so .ORG 0 = $8000
.endif
.EMPTYFILL $00

;------------------------------------------------------------------------------
; Note: EmptyHandler is defined in hdr.asm (required by vector tables)
;------------------------------------------------------------------------------

;==============================================================================
; Hardware Initialization
;==============================================================================

.SECTION ".init" SEMIFREE

;------------------------------------------------------------------------------
; InitHardware - Initialize All SNES Registers
;------------------------------------------------------------------------------
; Sets PPU and CPU registers to safe defaults.
; Screen is blanked during initialization.
;------------------------------------------------------------------------------
InitHardware:
    rep #$10            ; 16-bit X/Y
    .INDEX 16
    sep #$20            ; 8-bit A
    .ACCU 8

    ; Screen off (force blank)
    lda #$8F
    sta $2100

    ; Clear sprite registers
    stz $2101           ; OBJSEL
    stz $2102           ; OAMADDL
    stz $2103           ; OAMADDH

    ; Clear BG mode and tilemap registers ($2105-$210C)
    ldx #$2105
-   stz.w $0000,x
    inx
    cpx #$210D
    bne -

    ; Clear scroll registers ($210D-$2114) - write twice each
    ldx #$210D
-   stz.w $0000,x
    stz.w $0000,x
    inx
    cpx #$2115
    bne -
    ; Vertical scroll defaults to -1, not 0: the PPU does not output
    ; scanline 0 (OBJ data for each line is fetched during the previous
    ; one), so VOFS = 0 shows tilemap lines 1-224 and the last picture line
    ; is the 29th tile row — usually never written, visible garbage on real
    ; hardware. "Many games set their vertical scroll values to -1 rather
    ; than 0" (anomie-regs, BG Scrolling). The NMI sync below and map.asm
    ; apply the same -1, so bgSetScroll(bg, x, 0) puts tilemap row 0 on the
    ; first picture line.
    lda #$FF
    sta $210E
    sta $210E
    sta $2110
    sta $2110
    sta $2112
    sta $2112
    sta $2114
    sta $2114

    ; VRAM increment mode
    lda #$80
    sta $2115

    ; Clear VRAM address
    stz $2116
    stz $2117

    ; Mode 7 - identity matrix
    stz $211A
    stz $211B
    lda #$01
    sta $211B
    stz $211C
    stz $211C
    stz $211D
    stz $211D
    stz $211E
    lda #$01
    sta $211E
    stz $211F
    stz $211F
    stz $2120
    stz $2120

    ; Clear CGRAM address and set background color to black
    stz $2121           ; CGADD = 0
    stz $2122           ; CGDATA low = 0 (black)
    stz $2122           ; CGDATA high = 0

    ; Clear window registers ($2123-$212B)
    ldx #$2123
-   stz.w $0000,x
    inx
    cpx #$212C
    bne -

    ; Main screen - BG1 enabled
    lda #$01
    sta $212C

    ; Sub screen disabled
    stz $212D
    stz $212E
    stz $212F

    ; Color math - disabled (backdrop color comes from CGRAM[0])
    stz $2130           ; CGWSEL: no clipping, no color math prevention
    stz $2131           ; CGADSUB: no color addition/subtraction
    lda #$E0            ; COLDATA: the three planes (bits 7-5), intensity 0:
    sta $2132           ; fixed colour black. 0 would select no plane and keep
                        ; the power-on value, unknown (testing/boot_coldata.py)

    ; Screen mode
    stz $2133

    ; CPU registers - disable interrupts initially
    stz $4200

    ; I/O port
    lda #$FF
    sta $4201

    ; Clear math/DMA registers ($4202-$420C, then set $420D for ROM speed)
    ldx #$4202
-   stz.w $0000,x
    inx
.ifdef FASTROM
    cpx #$420D
    bne -
    lda #$01
    sta.w $420D             ; Enable FastROM access speed
.else
    cpx #$420E
    bne -
.endif

    ;--------------------------------------------------------------------------
    ; Initialize OAM buffer to hide all sprites
    ;--------------------------------------------------------------------------
    ; The NMI handler DMAs oamMemory to hardware OAM every frame.
    ; If not initialized, garbage sprites appear on screen.
    ; Y position = 240 ($F0) hides sprites below visible screen.
    ;--------------------------------------------------------------------------
    ; Set data bank to $7E to access oamMemory with absolute addressing
    pea $7E7E
    plb
    plb

    rep #$20            ; 16-bit A
    .ACCU 16
    ldx #0
    lda #$00F0          ; Little-endian: low byte=$F0 (Y=240), high byte=$00 (tile=0)
@oam_clear_loop:
    stz.w oamMemory,x   ; X position = 0
    sta.w oamMemory+1,x ; Y = 240, tile = 0
    stz.w oamMemory+3,x ; attributes = 0 (only low byte matters)
    inx
    inx
    inx
    inx
    cpx #512            ; 128 sprites × 4 bytes
    bne @oam_clear_loop

    ; Initialize OAM extension table (32 bytes) to $55
    ; Pattern 0x55 = 01010101: X high bit set for all sprites.
    ; Combined with Y=240, this pushes sprites fully off-screen.
    ; Without X high bit, large sprites (32x32+) at Y=240 wrap to top.
    ; Must match oamClear() behavior to prevent startup sprite glitch.
    sep #$20            ; 8-bit A for byte store
    .ACCU 8
    lda #$55
    ldx #0
@oam_ext_clear:
    sta.w oamMemory+512,x
    inx
    cpx #32
    bne @oam_ext_clear

    ; Restore data bank to $00
    pea $0000
    plb
    plb

    ;--------------------------------------------------------------------------
    ; DMA initialized OAM buffer to hardware OAM (screen is off)
    ;--------------------------------------------------------------------------
    ; Without this, hardware OAM retains power-on garbage until the first
    ; WaitForVBlank triggers an OAM DMA — causing 1-2 frames of corrupted
    ; sprites when the screen turns on.
    ;--------------------------------------------------------------------------
    rep #$20
    .ACCU 16
    stz.w $2102             ; OAM address = 0

    lda.w #$0400
    sta.w $4370             ; DMA mode: CPU→PPU, auto-inc, dest $2104 (OAMDATA)

    lda.w #oamMemory
    sta.w $4372             ; Source address
    sep #$20
    .ACCU 8
    lda.b #:oamMemory       ; Source bank ($7E)
    sta.w $4374

    rep #$20
    .ACCU 16
    lda.w #$0220            ; 544 bytes
    sta.w $4375

    sep #$20
    .ACCU 8
    lda.b #$80
    sta.w $420B             ; Start DMA channel 7

    rts

.ENDS

;==============================================================================
; Entry Point
;==============================================================================

.SECTION ".start" SEMIFREE

.ACCU 16
.INDEX 16
.16BIT

;------------------------------------------------------------------------------
; Start - Reset Vector Entry Point
;------------------------------------------------------------------------------
Start:
    sei                 ; Disable interrupts

    ; Switch to native mode
    clc
    xce

.ifdef CODE_IN_MIRROR
    jml.l FastStart         ; Jump to the code's mirror ($80, or $C0 for HiROM)
FastStart:
.endif

    ; 16-bit X/Y, 8-bit A
    rep #$18
    .INDEX 16
    sep #$20
    .ACCU 8

    ; Force blank FIRST. Until InitHardware ran, INIDISP held whatever the
    ; PPU powered on with, and the screen showed whatever VRAM/CGRAM held —
    ; on Mesen2 (randomised power-on state) a burst of garbage that the
    ; bank-0 clear + the far-band zero-fill (chantier B2) stretched to
    ; 40.9 ms = 2.5 frames, visible on first launch, gone on "reload"
    ; (memory kept). luna zero-fills everything, so it could not show it.
    ; Long addressing: DBR is not set up yet. InitHardware writes $8F
    ; again; that is fine. Arbitrated against the SNES corpus
    ; (2026-09-08): "most of the PPU registers start in an unknown state"
    ; and "the first registers to reset should be the NMITIMEN and HDMAEN
    ; registers. This will prevent Interrupts or HDMA from erroneously
    ; changing the PPU registers in the middle of the routine"
    ; (snes.nesdev.org/wiki/Init_code, arbiter); "VRAM, CGRAM, OAM and
    ; WRAM hold whatever the silicon happened to power up as — emulators
    ; often clear that memory for you" (oldmachines.io, the trap luna
    ; fell into). So: blank the screen, then silence NMI/IRQ/auto-joypad
    ; and HDMA, all before the 40 ms of memory clears below — a channel
    ; left enabled by a random HDMAEN would otherwise write junk to the
    ; PPU (or into $2180-$2183 during the far-band zero-fill) on real
    ; hardware and on any emulator that randomises power-on state.
    lda #$8F
    sta.l $002100       ; INIDISP: forced blank, brightness 15
    lda #$00            ; (stz has no long addressing mode)
    sta.l $004200       ; NMITIMEN: no NMI, no IRQ, no auto-joypad yet
    sta.l $00420C       ; HDMAEN: no HDMA channel running through the clears

.ifdef SA1
    ; SA-1: Enable I-RAM writes for the SNES CPU via SIWP ($2229).
    ; Each bit is a write-ENABLE flag for one 256-byte I-RAM page:
    ; bit=1 writable, $FF = fully writable. Resolved 2026-09-02 —
    ; fullsnes, the Nintendo dev manual (book 2 §4.1.25) and nocash
    ; (nesdev p=237542) agree; Mesen2/snes9x/luna behave accordingly.
    ; The Super Famicom Dev Wiki page states the OPPOSITE and is wrong
    ; — do not "fix" this to $00 (it write-blocks I-RAM and fails the
    ; self-test below with sa1_status=$FF).
    ; See KNOWN_LIMITATIONS.md "SA-1 SIWP/CIWP".
    lda #$FF
    sta.l $002229           ; SIWP = $FF (writable per Mesen2/snes9x)
.endif

    ; Set up stack at $1FFF
    ldx #$1FFF
    txs

    ; Zero-initialize low WRAM ($0000-$1FFF) — BSS clear
    ; Stack is empty (SP=$1FFF), so safe to zero the entire 8KB range.
    ; InitHardware (next) will overwrite OAM ($0300-$051F) with proper values.
    ; CopyInitData (later) will overwrite initialized statics from ROM.
    pea $0000           ; Set DBR=$00 for bank $00 WRAM access
    plb
    plb
    rep #$20            ; 16-bit A for 2-byte stores
    .ACCU 16
    lda #$0000
    ldx #$2000          ; Clear 8KB: $0000-$1FFF
-   dex
    dex
    sta.w $0000,x
    bne -
    sep #$20            ; Restore 8-bit A for InitHardware
    .ACCU 8

    ; Zero-fill the far C band ($7E:2000-$FFFF, 56 KB) — chantier B2.
    ; __far objects (`.RAMSECTION ".far.N" BANK $7E SLOT 2`) get the same
    ; zero-initialised guarantee as bank-0 statics. One fixed-source DMA
    ; to the WRAM data port: 56 KB at 8 master cycles/byte ≈ 21 ms, once,
    ; before any lib init (the lib's own bank-$7E state — map, lzss — is
    ; set up by its init functions anyway). Safe here: NMI is still off
    ; (NMITIMEN and HDMAEN were zeroed at the reset vector, so nothing can
    ; touch $2180-$2183 mid-transfer).
    stz.w $2181         ; WMADDL = $00
    lda #$20
    sta.w $2182         ; WMADDM = $20  → $7E:2000
    stz.w $2183         ; WMADDH = 0    → bank $7E
    lda #$08
    sta.w $4300         ; DMAP0: CPU→PPU, fixed A-address, 1 byte/transfer
    lda #$80
    sta.w $4301         ; BBAD0: $2180 (WMDATA)
    ldx #ZeroByte
    stx.w $4302         ; A1T0 = address of a zero byte in ROM
    lda #:ZeroByte
    sta.w $4304         ; A1B0 = its bank
    ldx #$E000
    stx.w $4305         ; DAS0 = 56 KB
    lda #$01
    sta.w $420B         ; MDMAEN: go (blocks until done)

    ; Initialize hardware
    jsr InitHardware

    ; Clear system flags
    stz vblank_flag
    stz oam_update_flag
    stz tilemap_update_flag

    ; Initialize VBlank callback to default (does nothing)
    rep #$20
    .ACCU 16
    lda #$FFFF
    sta tilemap_dirty_lo    ; no byte of the text buffer written yet (hi is 0)
    .ACCU 16
    lda #DefaultNmiCallback
    sta nmi_callback
    sep #$20
    .ACCU 8
    lda #:DefaultNmiCallback
    sta nmi_callback+2

    ; Initialize hardware IRQ vector to default (ack + rti)
    rep #$20
    .ACCU 16
    lda #DefaultIrqHandler
    sta irq_callback
    sep #$20
    .ACCU 8
    lda #:DefaultIrqHandler
    sta irq_callback+2

    ; Initialize dynamic sprite NMI flush hook to default no-op.
    ; oamInitDynamicSprite repoints it at oamDynamicNmiFlush when the
    ; dynamic sprite engine is brought up.
    rep #$20
    .ACCU 16
    lda #DefaultDynamicFlush
    sta dynamic_flush_hook
    sep #$20
    .ACCU 8
    lda #:DefaultDynamicFlush
    sta dynamic_flush_hook+2

    ; Clear frame counters (16-bit)
    rep #$20
    .ACCU 16
    stz frame_count
    stz frame_count_svg
    stz lag_frame_counter
    sep #$20
    .ACCU 8

    ; Switch to 16-bit mode
    rep #$30
    .ACCU 16
    .INDEX 16

    ; Set Direct Page to compiler registers
    lda #tcc__r0
    tcd

    ; Set Data Bank to $7E (Work RAM) for variable access
    pea $7E7E
    plb
    plb

    ; Clear compiler registers
    stz tcc__r0
    stz tcc__r1

    ; Reset Data Bank to $00 for hardware register access
    pea $0000
    plb
    plb

    ; Initialize static variables (copy init data from ROM to RAM)
    jsr CopyInitData

.ifdef RAM_CODE
    ; RAM code window (RAM_CODE_SIZE, templates/ram_code_start.asm): copy
    ; RamCodeStart..RamCodeEnd from its ROM home in bank $01 to the same
    ; 16-bit address in bank $7E, where its labels were linked. Byte by byte:
    ; a word copy of an odd-sized window would write $7F:0000.
    sep #$20
    .ACCU 8
    rep #$10
    .INDEX 16
    ldx #$0000
    cpx #(RamCodeEnd - RamCodeStart)
    beq +
-   lda.l $010000 + (RamCodeStart & $FFFF),x
    sta.l RamCodeStart,x
    inx
    cpx #(RamCodeEnd - RamCodeStart)
    bne -
+   rep #$20
    .ACCU 16
.endif

.ifdef SUPERFX
    ;--------------------------------------------------------------------------
    ; SuperFX (GSU) Initialization
    ;--------------------------------------------------------------------------
    ; BEFORE the NMI is enabled (since 2026-09-29): a Super FX cart's native
    ; NMI vector is $0108, and until the stubs below are written it holds
    ; nothing. The block used to run after `sta $4200`, leaving a window in
    ; which a VBlank would have jumped into empty RAM.
    ;--------------------------------------------------------------------------
    ; Put GSU in known state: SNES CPU owns all buses, SRAM writable.
    ; The GSU is NOT started here — user code calls gsuRun() when ready.
    ;--------------------------------------------------------------------------
    sep #$20
    .ACCU 8

    ; SCMR: SNES CPU owns ROM and RAM (GSU dormant)
    lda #$00
    sta.l $303A

    ; BRAMR: enable SRAM writes from SNES CPU side
    lda #$01
    sta.l $3033

    ; Read GSU version register to confirm hardware present
    lda.l $303B             ; VCR (Version Code Register)
    sta.l superfx_status    ; 0 = no GSU, non-zero = chip version

    ; Install the WRAM interrupt vectors (.gsu_vectors above): 16 bytes,
    ; four `JML handler`, copied from gsu_vector_stubs in hdr_superfx.asm.
    rep #$10
    .INDEX 16
    ldx #$0000
-   lda.l gsu_vector_stubs,x
    sta.l gsu_vec_brk,x
    inx
    cpx #16
    bne -
    ; Their targets (gsu_nmi_blob & co., below) are in the RAM code window,
    ; copied with the rest of it right after CopyInitData.
    lda #$00
    sta.l gsu_owns_cart     ; the GSU owns nothing until gsuLaunch says so
    sta.l gsu_stop_irqs     ; no GSU IRQ on STOP seen yet
    rep #$20
    .ACCU 16
.endif

    ; Enable NMI (VBlank interrupt)
    sep #$20
    .ACCU 8
    lda #$81            ; NMI + auto joypad
    sta $4200
    sta nmitimen_shadow ; Keep the write-only reg's software copy in sync
    rep #$20
    .ACCU 16

.ifdef SA1
    ;--------------------------------------------------------------------------
    ; SA-1 Coprocessor Initialization
    ;--------------------------------------------------------------------------
    ; 1. Enable I-RAM write access for both CPUs
    ; 2. Set SA-1 reset vector to SA1Start label
    ; 3. Release SA-1 from reset
    ;--------------------------------------------------------------------------
    sep #$20
    .ACCU 8

    ; === SA-1 INIT ===

    ; 1. Enable I-RAM writes (redundant with early init, but safe)
    ;    bit=1 = write-enable, $FF = fully writable — see the SIWP note
    ;    at the early-init site above.
    lda #$FF
    sta.l $002229           ; SIWP = $FF (I-RAM fully writable)

    ; 1b. Let the SNES CPU write BW-RAM (the SA-1 cart's battery RAM, seen at
    ;     $40-$4F): SBWE ($2226) bit 7, 0 = protect, 1 = write enable
    ;     (fullsnes, SA-1 memory control, corpus 9521b0ad16facd8b; initial
    ;     value $00). Without it the sram module's writes to $40:xxxx were
    ;     dropped — measured on luna 2026-09-26 — and USE_SRAM was refused.
    lda #$80
    sta.l $002226           ; SBWE: SNES CPU BW-RAM writes enabled

    ; 2. SELF-TEST: verify SNES CPU can write/read I-RAM
    ;    Use STA.L/LDA.L to force bank $00 (bypass DB)
    lda #$42
    sta.l $003000           ; Write $42 to I-RAM (bank $00 explicit)
    lda.l $003000           ; Read it back (bank $00 explicit)
    cmp #$42
    bne _sa1_iram_fail      ; I-RAM access broken!

    ; 3. Clear I-RAM flag
    lda #$00
    sta.l $003000

    ; 4. Set SA-1 reset vector
    lda #<SA1Start
    sta $2203               ; CRVL: reset vector low byte
    lda #>SA1Start
    sta $2204               ; CRVH: reset vector high byte

    ; 5. Release SA-1 from reset
    lda #$00
    sta $2200               ; CCNT: release

    ; 6. Wait for SA-1 to write $A5 to I-RAM
    ldy #$FFFF
-   lda.l $003000
    cmp #$A5
    beq +
    dey
    bne -
+
    sta.l sa1_status
    bra _sa1_init_done

_sa1_iram_fail:
    ; Store $FF to indicate I-RAM access failure (different from $A5 or timeout)
    lda #$FF
    sta.l sa1_status

_sa1_init_done:
    rep #$20
    .ACCU 16
.endif


    ; Call main() - use JSL since generated code returns with RTL
    jsl main

    ; main() returned - halt
    ; QBE returns value in A register (already there after jsl main returns)
    sep #$20
    .ACCU 8
    sta $FFFD           ; Store for test runners
    stp                 ; Stop CPU

; Fixed DMA source for the bank-$7E zero-fill above (chantier B2).
ZeroByte:
    .db 0

.ENDS

;==============================================================================
; Initialized Data Copy Routine
;==============================================================================
; Copies initialized static variable data from ROM to RAM at startup.
;
; Init data format (generated by compiler for each initialized static):
;   [target_addr:2][target_bank:1][size:2][data:N]
;
; The bank byte (chantier B2) is $00 for the C RAM band and $7E for
; __far objects (QBE `.RAMSECTION ".far.N" BANK $7E SLOT 2`); the copy
; writes through a 24-bit pointer so one loop serves both. The source
; stays 16-bit: .data_init is SEMIFREE in bank $00 (DBR = 0 here).
;
; End marker: target_addr = 0
;
; The DataInitStart symbol points to the base .data_init section.
; A placeholder byte precedes the actual init records.
; All .data_init.N sections are appended by WLA-DX using APPENDTO.
;==============================================================================

.SECTION ".copy_init" SEMIFREE

CopyInitData:
    rep #$30            ; 16-bit A and X/Y
    .ACCU 16
    .INDEX 16

    ; Load address of init data start (skip 1-byte placeholder)
    lda #DataInitStart + 1
    sta tcc__r0         ; tcc__r0 = current ROM pointer (low word)

@init_loop:
    ; Read target RAM address
    lda (tcc__r0)
    beq @init_done      ; If target_addr == 0, we're done
    sta tcc__r2         ; tcc__r2 = RAM target address (low 16)

    ; Read target bank (1 byte at +2) into tcc__r2+2 = the 24-bit
    ; destination's bank byte (tcc__r2h, unused by this routine otherwise)
    ldy #2
    sep #$20
    .ACCU 8
    lda (tcc__r0),y
    sta tcc__r2+2
    rep #$20
    .ACCU 16

    ; Read size (2 bytes at +3)
    ldy #3
    lda (tcc__r0),y
    beq @next_record    ; If size == 0, skip to next (shouldn't happen)
    sta tcc__r4         ; tcc__r4 = size

    ; Source is at tcc__r0 + 5 (after addr, bank and size fields)
    lda tcc__r0
    clc
    adc #5
    sta tcc__r1         ; tcc__r1 = ROM source address

    ; Copy loop: copy tcc__r4 bytes from (tcc__r1) to [tcc__r2] (24-bit)
    ; IMPORTANT: Use 8-bit A to copy exactly 1 byte per iteration.
    ; 16-bit lda/sta would write 2 bytes per iteration, causing a
    ; 1-byte overrun past the target on the final iteration.
    sep #$20            ; 8-bit A (X/Y remain 16-bit)
    .ACCU 8
    ldy #0
@copy_byte:
    lda (tcc__r1),y
    sta [tcc__r2],y     ; indirect long: bank from tcc__r2+2
    iny
    cpy tcc__r4
    bne @copy_byte
    rep #$20            ; restore 16-bit A
    .ACCU 16

@next_record:
    ; Move to next init record: tcc__r0 += 5 + size
    lda tcc__r0
    clc
    adc #5              ; Skip addr, bank and size fields
    adc tcc__r4         ; Skip data bytes
    sta tcc__r0
    bra @init_loop

@init_done:
    rts

.ENDS

;==============================================================================
; NMI (VBlank) Handler
;==============================================================================

.ifdef CODE_IN_MIRROR
; The vector's target is a section of its own, addressed in bank $00 where the
; program counter is when it runs: a profile or a coverage set folds the PC
; onto the label that has its address, so the jump below is counted as
; NmiEntry (it was counted against whatever label sat nearest in bank $00).
.SECTION ".nmi_entry" SEMIFREE BASE $00
NmiEntry:                   ; the vector's target, in bank $00
    jml.l NmiHandler        ; Jump to the code's mirror ($80, or $C0 for HiROM)
.ENDS
.endif

.SECTION ".nmi" SEMIFREE

;------------------------------------------------------------------------------
; NmiHandler - VBlank Interrupt
;------------------------------------------------------------------------------
; Called at the start of each VBlank period (~60Hz).
; Uses PVSnesLib handshake protocol:
;   - Main thread sets vblank_flag=1 via WaitForVBlank ("I'm ready")
;   - NMI handler checks flag: if 0 → lag frame (skip work), if 1 → do work
;   - NMI handler clears flag=0 when done ("acknowledged")
;   - Main thread wakes from WAI, sees flag=0, proceeds
;
; Execution order (PVSnesLib-aligned):
;   1. OAM DMA        — VBlank-critical (VRAM write)
;   2. Tilemap DMA    — VBlank-critical (VRAM write)
;   3. BG scroll sync — VBlank-critical (PPU register write)
;   4. User callback  — not VBlank-critical
;   5. Joypad read    — not VBlank-critical ($4218/$421A readable anytime)
;   6. Mouse read     — not VBlank-critical ($4016/$4017 serial)
;   7. Super Scope    — not VBlank-critical (PPU latch + $421A)
;
; WARNING: Do NOT use the WRAM data port ($2180-$2183) in NMI code.
; Main-thread code (HDMA table construction, map streaming, object updates)
; writes multi-byte sequences to $2180 with an address set via $2181-$2183.
; If NMI fires mid-sequence and touches $2180-$2183, the address/data will
; be corrupted silently when the main thread resumes.
;------------------------------------------------------------------------------
.ifndef CODE_IN_MIRROR
NmiEntry:                   ; SA-1 and Super FX: the handler is the vector's target
.endif
NmiHandler:                 ; where the handler runs: profiles name it here
    rep #$38            ; Clear M, X, and D flags (16-bit A/X/Y, binary mode)
    .ACCU 16
    .INDEX 16
    pha
    phx
    phy
    phd
    phb                 ; Save data bank

    ; Did this NMI land between WaitForVBlank's `sta vblank_flag` and its
    ; `wai`? The flag is then 1, so this NMI does the VBlank work and clears
    ; it, and the `wai` would sleep until the NEXT NMI, which finds the flag
    ; at 0 and counts as a lag frame: a frame lost with the main thread on
    ; time (a window of one instruction, found on a long run, 2026-11-08;
    ; testing/fixtures/stress/wait_race). Return to the instruction after
    ; the `wai` instead. The frame the interrupt pushed, from S: B(1) D(2)
    ; Y(2) X(2) A(2), then P(1) PC(2) PBR(1): PC at 11,s, PBR at 13,s.
    ; ~10 cycles per NMI when it did not (the usual case).
    lda 11,s
    cmp.w #vblank_wai
    bne @not_in_wait
    sep #$20
    .ACCU 8
    lda 13,s
    cmp.b #:vblank_wai
    rep #$20
    .ACCU 16
    bne @not_in_wait
    lda 11,s
    inc a
    sta 11,s
@not_in_wait:

    ; Set direct page to NMI register area (PVSnesLib-style DP isolation)
    ; D = tcc__nmi_registers (page-aligned, != 0)
    ; All dp-relative accesses in callback C code now hit NMI registers,
    ; not main thread registers. No save/restore needed.
    lda #tcc__nmi_registers
    tcd

    ; Set data bank to $00 for hardware registers
    pea $0000
    plb
    plb

    ; Acknowledge NMI
    sep #$20
    .ACCU 8
    lda $4210

    ; Increment frame counter (always, even on lag frames)
    ; NOTE: With D != 0, all system variable accesses MUST use .w (absolute)
    rep #$20
    .ACCU 16
    inc.w frame_count

    ;--------------------------------------------------------------------------
    ; Handshake check: is main thread ready?
    ;--------------------------------------------------------------------------
    sep #$20
    .ACCU 8
    lda.w vblank_flag
    bne @vblank_work        ; flag=1 → main thread called WaitForVBlank, do work

    ; Lag frame — main thread still computing, skip all VBlank work
    rep #$20
    .ACCU 16
    inc.w lag_frame_counter
.ifdef SUPERFX
    ; ...except a presented Super FX frame, when the game opted in
    ; (gsuPresentInit's GSU_PRESENT_ON_LAG_FRAMES; lib superfx.asm)
    jsl gsu_present_step_lag
.endif
    ; ...and the lag-frame callback, when one is set (nmiSetLag). Same call
    ; as the user callback below: D on the NMI registers, DB $7E, the
    ; software mul/div (in_nmi_ctx). The main thread was interrupted
    ; anywhere, so the callback's rules are stricter (interrupt.h).
    sep #$20
    .ACCU 8
    lda.w nmi_has_lag_callback
    beq @lag_done
    lda #$80
    sta.w in_nmi_ctx
    rep #$30
    .ACCU 16
    .INDEX 16
    pea $7E7E
    plb
    plb
    phk
    pea @lag_callback_done-1
    jml [nmi_lag_callback]
@lag_callback_done:
    pea $0000
    plb
    plb
    sep #$20
    .ACCU 8
    bit.w in_nmi_ctx        ; V = bit 6: the callback saved the 32-bit slots
    bvc +
    jsr Rt32NmiRestore
+   stz.w in_nmi_ctx
@lag_done:
    rep #$20
    .ACCU 16
    jmp @nmi_restore

@vblank_work:
    rep #$20
    .ACCU 16

    ;==========================================================================
    ; Dynamic sprite engine: end-of-frame + VRAM tile queue flush (via hook)
    ;==========================================================================
    ; The hook defaults to a no-op stub (~25 cycles). When the dynamic sprite
    ; engine is initialized, oamInitDynamicSprite repoints it at the real
    ; flush function (oamDynamicNmiFlush) which calls
    ; oamInitDynamicSpriteEndFrame (hides unused sprites + sets oam_update_flag)
    ; followed by oamVramQueueUpdate (DMAs queued sprite tiles to VRAM).
    ;
    ; Runs BEFORE OAM DMA so the just-set oam_update_flag is honoured this
    ; frame, and so sprite tiles arrive in VRAM before the OAM entries that
    ; reference them.
    ;==========================================================================
    phk                             ; Push current program bank
    pea @dynamic_flush_done-1       ; Push return offset (for RTL)
    jml [dynamic_flush_hook]        ; Long indirect call
@dynamic_flush_done:

    ;==========================================================================
    ; VRAM-CRITICAL SECTION — must complete during VBlank
    ;==========================================================================
    ; PVSnesLib order: OAM DMA → tilemap DMA → scroll sync FIRST,
    ; then callback and input reading (which are NOT VBlank-critical).
    ; This maximizes the time available for VRAM writes.
    ;==========================================================================

    sep #$20            ; 8-bit A for flag checks
    .ACCU 8

    ;--------------------------------------------------------------------------
    ; 1. Transfer OAM buffer to hardware during VBlank (inline DMA)
    ;--------------------------------------------------------------------------
    ; Inline OAM DMA replaces the C oamUpdate() call (~200+ cycle savings).
    ; Uses DMA channel 7 (channel 0 reserved for main-thread dmaCopyVram).
    ; PVSnesLib reference: vblank.asm lines 670-687.
    ;
    ; NOTE: All system variable accesses use .w (absolute addressing) because
    ; D = tcc__nmi_registers (!= 0). Without .w, WLA-DX may emit DP-relative
    ; instructions that would read from the wrong address.
    ;--------------------------------------------------------------------------
    lda.w oam_update_flag
    beq @oam_done
    stz.w oam_update_flag

    ; Set OAM address to 0 (word register — use 16-bit A)
    rep #$20
    .ACCU 16
    stz.w $2102             ; OAMADDL/H = 0

    ; DMA channel 7: CPU→PPU, auto-increment, dest $2104 (OAMDATA)
    lda.w #$0400
    sta.w $4370             ; $4370 = mode ($00), $4371 = dest ($04)

    ; Source: oamMemory ($7E:0300)
    lda.w #oamMemory
    sta.w $4372             ; Source address low/high
    sep #$20
    .ACCU 8
    lda.b #:oamMemory       ; Source bank ($7E)
    sta.w $4374

    ; Transfer size: 544 bytes ($0220)
    rep #$20
    .ACCU 16
    lda.w #$0220
    sta.w $4375             ; DMA size

    ; Start DMA channel 7
    sep #$20
    .ACCU 8
    lda.b #$80
    sta.w $420B             ; MDMAEN: channel 7
@oam_done:

    ;--------------------------------------------------------------------------
    ; 2. Transfer tilemap buffer to VRAM during VBlank
    ;--------------------------------------------------------------------------
    lda.w tilemap_update_flag
    beq +
    stz.w tilemap_update_flag
    jsl tilemapFlushNmi
    sep #$20            ; Restore 8-bit A after the flush
    .ACCU 8
+

    ;--------------------------------------------------------------------------
    ; 3. Sync BG scroll shadows to hardware ($210D-$2114)
    ;--------------------------------------------------------------------------
    ; Opt 4: Only write dirty BGs (saves ~64-128 cycles when few BGs scroll)
    ; 8-bit A, data bank $00
    lda.w bg_scroll_dirty
    bne @scroll_go        ; Nothing dirty → skip all (the block outgrew a
    jmp @scroll_done      ; short branch when VOFS gained the 16-bit -1)
@scroll_go:

    bit #$01
    beq @bg1_done
    lda.w bg_scroll_x      ; BG1 H low
    sta $210D
    lda.w bg_scroll_x+1    ; BG1 H high
    sta $210D
    rep #$20
    .ACCU 16
    lda.w bg_scroll_y    ; BG1 V: hardware wants y - 1 (scanline 0 is
    dec a                  ; never output; anomie-regs "BG Scrolling")
    sep #$20
    .ACCU 8
    sta $210E
    xba
    sta $210E
    lda.w bg_scroll_dirty   ; Reload for next test
@bg1_done:

    bit #$02
    beq @bg2_done
    lda.w bg_scroll_x+2    ; BG2 H low
    sta $210F
    lda.w bg_scroll_x+3    ; BG2 H high
    sta $210F
    rep #$20
    .ACCU 16
    lda.w bg_scroll_y+2    ; BG2 V: hardware wants y - 1 (scanline 0 is
    dec a                  ; never output; anomie-regs "BG Scrolling")
    sep #$20
    .ACCU 8
    sta $2110
    xba
    sta $2110
    lda.w bg_scroll_dirty   ; Reload for next test
@bg2_done:

    bit #$04
    beq @bg3_done
    lda.w bg_scroll_x+4    ; BG3 H low
    sta $2111
    lda.w bg_scroll_x+5    ; BG3 H high
    sta $2111
    lda.w bg3_opt          ; Z: 0 = BG3 displayed, 1 = offset table
    rep #$20               ; (rep leaves Z alone)
    .ACCU 16
    bne @bg3_raw
    lda.w bg_scroll_y+4    ; BG3 V: hardware wants y - 1 (scanline 0 is
    dec a                  ; never output; anomie-regs "BG Scrolling")
    bra @bg3_vofs
@bg3_raw:
    .ACCU 16
    lda.w bg_scroll_y+4    ; offset-per-tile: VOFS picks the table's rows
@bg3_vofs:                 ; (H row = VOFS / 8, V row = the next), raw
    .ACCU 16
    sep #$20
    .ACCU 8
    sta $2112
    xba
    sta $2112
    lda.w bg_scroll_dirty   ; Reload for next test
@bg3_done:

    bit #$08
    beq @bg4_done
    lda.w bg_scroll_x+6    ; BG4 H low
    sta $2113
    lda.w bg_scroll_x+7    ; BG4 H high
    sta $2113
    rep #$20
    .ACCU 16
    lda.w bg_scroll_y+6    ; BG4 V: hardware wants y - 1 (scanline 0 is
    dec a                  ; never output; anomie-regs "BG Scrolling")
    sep #$20
    .ACCU 8
    sta $2114
    xba
    sta $2114
@bg4_done:

    stz.w bg_scroll_dirty   ; Clear all dirty bits
@scroll_done:

.ifdef SUPERFX
    ;--------------------------------------------------------------------------
    ; 3b. Super FX presentation (gsuPresent, lib superfx.asm): moves a queued
    ; framebuffer from Game Pak RAM to VRAM with what is left of the blank.
    ; Last of the VBlank-critical steps, since it uses the rest of the window.
    ; Returns at once when no frame is queued.
    ;--------------------------------------------------------------------------
    jsl gsu_present_step
.endif

    ;==========================================================================
    ; NON-CRITICAL SECTION — callback + input reading
    ;==========================================================================
    ; These do NOT require VBlank timing:
    ;   - User callback: runs C code, accesses RAM (not VRAM)
    ;   - Joypads: reads $4218/$421A (readable anytime after auto-read completes)
    ;   - Mouse: reads $4016/$4017 (serial registers, no VBlank dependency)
    ;   - Super Scope: reads PPU latch + $421A (no VBlank dependency)
    ;==========================================================================

    ;--------------------------------------------------------------------------
    ; 4. Call user VBlank callback
    ;--------------------------------------------------------------------------
    ; PVSnesLib-style DP isolation: D = tcc__nmi_registers, so the callback's
    ; dp-relative accesses (lda.b tcc__r0, etc.) automatically hit the NMI
    ; register area — no save/restore needed (~260 cycle savings).
    ;
    ; Opt 7: Skip callback entirely when default no-op is active.
    ;
    ; JML [nmi_callback] reads from bank $00 absolute address nmi_callback
    ; (65816 JML indirect always reads from bank 0, ignoring D).
    ;--------------------------------------------------------------------------
    ; Fast callback check: single byte flag (saves ~18 cycles vs 24-bit compare)
    sep #$20
    .ACCU 8
    lda.w nmi_has_callback
    beq @skip_callback      ; 0 = no callback → skip

    rep #$30                ; 16-bit A/X/Y for callback
    .ACCU 16
    .INDEX 16

@do_callback:
    ; Flag the NMI context so the mul/div runtime avoids the hardware
    ; unit (non-reentrancy — see in_nmi_ctx decl).
    sep #$20
    .ACCU 8
    lda #$80
    sta.w in_nmi_ctx
    rep #$20
    .ACCU 16

    ; Set data bank to $7E for C variable access
    ; D already = tcc__nmi_registers (callback uses NMI register space)
    pea $7E7E
    plb
    plb
    ; Push return address - 1 for RTL (bank:addr-1)
    phk                 ; Push current program bank
    pea @callback_done-1
    jml [nmi_callback]  ; Indirect long jump (reads from bank $00 absolute)
@callback_done:

    ; Restore data bank to $00 for hardware register access
    pea $0000
    plb
    plb

    sep #$20
    .ACCU 8
    bit.w in_nmi_ctx        ; V = bit 6: the callback saved the 32-bit slots
    bvc +
    jsr Rt32NmiRestore
+   stz.w in_nmi_ctx
    rep #$20
    .ACCU 16

@skip_callback:
    sep #$20            ; 8-bit A
    .ACCU 8
    rep #$10            ; 16-bit X/Y (needed for ScanMPlay5)
    .INDEX 16

    ;--------------------------------------------------------------------------
    ; 5. Wait for Auto-Joypad + Read All Inputs
    ;--------------------------------------------------------------------------
    ; Auto-joypad completes ~4K master clocks into VBlank. Must wait before
    ; ANY input reading (pads, MP5, mouse, or scope).
    ;--------------------------------------------------------------------------
    lda #$01
-   bit.w $4212         ; REG_HVBJOY bit 0 = auto-joypad busy
    bne -

    ;--------------------------------------------------------------------------
    ; 5a. Read MultiPlayer5 pads 2-4 (if connected)
    ;--------------------------------------------------------------------------
    ; MP5 is mutually exclusive with mouse/scope. If MP5 is active, we read
    ; pads 2-4 here via bit-banging, then fall through to read pads 0-1.
    ; Mouse and scope are skipped (PVSnesLib behavior).
    ;--------------------------------------------------------------------------
    lda.w snes_mplay5
    beq @mp5_done
        jsl CallMPlay5Reader
@mp5_done:

    ;--------------------------------------------------------------------------
    ; 5b. Read Joypads 0 & 1
    ;--------------------------------------------------------------------------
    rep #$20            ; 16-bit A for joypad reads
    .ACCU 16

    ; Save previous state
    lda.w pad_keys
    sta.w pad_keysold
    lda.w pad_keys+2
    sta.w pad_keysold+2

    ; Read joypad 1 (16-bit load gets both JOY1L and JOY1H)
    lda $4218           ; 16-bit: A = JOY1H:JOY1L
    bit #$000F          ; Validate: bits 0-3 must be zero for valid joypad
    beq +
        lda #$0000      ; Invalid input - clear it
+   sta.w pad_keys

    ; Compute edge detection: (current ^ old) & current = newly pressed
    eor.w pad_keysold
    and.w pad_keys
    sta.w pad_keysdown

    ; Read joypad 2
    lda $421A           ; 16-bit: A = JOY2H:JOY2L
    bit #$000F          ; Validate: bits 0-3 must be zero for valid joypad
    beq ++
        lda #$0000      ; Invalid input - clear it
++  sta.w pad_keys+2

    eor.w pad_keysold+2
    and.w pad_keys+2
    sta.w pad_keysdown+2

    ;--------------------------------------------------------------------------
    ; 5b. Pad presence: the 17th serial bit (padIsConnected)
    ;--------------------------------------------------------------------------
    ; Auto-read clocked 16 bits out of each port. A joypad then returns 1s
    ; until it is latched again (anomie-regs, Joypads: "16 bits of data out
    ; Data1, then one bits until latched again"), so one more manual read of
    ; the port's data line says whether a pad answered — the detection the
    ; snesdev-wiki Multitap page uses ("read $4017 one extra time for the
    ; 17th bit"). What an EMPTY port returns is stated by no reference;
    ; luna, ares and Mesen2 all return 0 there, and this is not yet measured
    ; on a console.
    ; Only bit 0 of $4016/$4017 is the data line ($4017 bits 2-4 read 1).
    ; A port whose signature nibble is not 0 holds another device: its
    ; flag stays 0 and its serial line is left alone — ReadMouse clocks the
    ; mouse's bits 17-32 itself below.
    sep #$20
    .ACCU 8
    stz.w pad_present
    stz.w pad_present+1
    lda $4218               ; JOY1L: bits 0-3 = device signature, 0 for a pad
    and #$0F
    bne @p1_present_done
        lda $4016
        and #$01
        sta.w pad_present
@p1_present_done:
    lda $421A               ; JOY2L
    and #$0F
    bne @p2_present_done
        lda $4017
        and #$01
        sta.w pad_present+1
@p2_present_done:

    ;--------------------------------------------------------------------------
    ; 5c. Skip mouse/scope if MultiPlayer5 active (incompatible devices)
    ;--------------------------------------------------------------------------
    sep #$20
    .ACCU 8
    lda.w snes_mplay5
    beq @no_mp5_skip
        jmp @scope_done     ; Skip mouse and scope entirely
@no_mp5_skip:

    ;--------------------------------------------------------------------------
    ; 6. Read Mouse (if connected) — via SUPERFREE subroutine
    ;--------------------------------------------------------------------------
    ; A is already 8-bit (sep #$20 from MP5 skip check above)
    lda.w mouse_con
    beq @mouse_done
        jsl CallMouseReader
@mouse_done:

    ;--------------------------------------------------------------------------
    ; 7. Read Super Scope (if connected) — via SUPERFREE subroutine
    ;--------------------------------------------------------------------------
    sep #$20                ; 8-bit A
    .ACCU 8
    lda.w scope_con
    beq @scope_done
        jsl CallScopeReader
@scope_done:

    ; Clear VBlank flag (handshake: signal main thread "done")
    sep #$20
    .ACCU 8
    stz.w vblank_flag

@nmi_restore:
    ; Restore and return
    rep #$30
    .ACCU 16
    .INDEX 16
    plb                 ; Restore data bank
    pld
    ply
    plx
    pla
    rti

;------------------------------------------------------------------------------
; DefaultNmiCallback - Default VBlank callback (does nothing)
;------------------------------------------------------------------------------
; This is called by NmiHandler when no user callback is registered.
; Simply returns immediately.
;------------------------------------------------------------------------------
DefaultNmiCallback:
    rtl

;------------------------------------------------------------------------------
; Rt32NmiRestore - put the 32-bit runtime's result slots back
;------------------------------------------------------------------------------
; Called after a user callback when bit 6 of in_nmi_ctx says the callback's
; first 32-bit multiply or divide saved the main thread's slots
; (rt32_nmi_save). The main thread may have been inside tcc_mul32 or a
; divide, or between its return and the `lda.l` that reads the high half:
; it finds its own values again. Entered and left with A 8-bit, DB $00.
;------------------------------------------------------------------------------
Rt32NmiRestore:
    .ACCU 8
    rep #$20
    .ACCU 16
    lda.w rt32_save
    sta.w mul32_hi
    lda.w rt32_save+2
    sta.w div32_qh
    lda.w rt32_save+4
    sta.w div32_rl
    lda.w rt32_save+6
    sta.w div32_rh
    sep #$20
    .ACCU 8
    rts

;------------------------------------------------------------------------------
; DefaultDynamicFlush - No-op stub for the dynamic sprite NMI flush hook.
;------------------------------------------------------------------------------
; The hook is JML-indirected from the VBlank handler. Until the dynamic
; sprite engine is initialized, it points here so the indirect call is a
; cheap no-op (PEA + JML + RTL ≈ 25 cycles per frame). Initializing the
; engine via oamInitDynamicSprite repoints the hook at oamDynamicNmiFlush.
;------------------------------------------------------------------------------
DefaultDynamicFlush:
    rtl

;------------------------------------------------------------------------------
; WaitForVBlank - PVSnesLib handshake protocol
;------------------------------------------------------------------------------
; Sets vblank_flag=1 ("main thread ready"), then halts with WAI.
; NMI handler sees flag=1, does VBlank work (OAM, tilemap, scroll, joypads),
; then clears flag=0. Main thread wakes, sees flag=0, proceeds.
;
; If game logic exceeds one frame (lag), flag stays 0 when NMI fires.
; NMI skips all work and increments lag_frame_counter. No silent VRAM
; corruption — lag is visible and debuggable.
;
; OAM contract — does NOT set oam_update_flag. The flag is the gate for the
; NMI handler's OAM DMA: only callers that mutated oamMemory[] this frame
; should set it (saves ~4.3 K cycles per frame on sprite-idle ROMs and
; eliminates a cold-boot garbage-DMA flicker on real hardware). Every
; OAM-mutating function in `lib/source/sprite.c` and the
; `oamSetFast` / `oamSetXYFast` macros set it themselves;
; user code writing oamMemory[] directly must do the same. See
; `KNOWN_LIMITATIONS.md` (Performance traps) for the canonical pattern.
;
; KEEP: X, Y (documented in interrupt.h, used by video.asm)
;------------------------------------------------------------------------------
WaitForVBlank:
    php
    sep #$20
    .ACCU 8
    lda #$01
    sta.l vblank_flag       ; Signal: "main thread ready"
vblank_wai:                 ; the NMI handler knows this address (see there)
    wai                     ; Halt until NMI
    lda.l vblank_flag
    bne vblank_wai          ; Loop until NMI clears flag to 0
    plp
    rtl

.ENDS

;------------------------------------------------------------------------------
; rt32_nmi_save - save the main thread's 32-bit result slots, once a callback
;------------------------------------------------------------------------------
; Called by tcc_mul32 / tcc_udivmod32 / tcc_sdivmod32 when they run inside
; a user NMI callback (in_nmi_ctx bit 7), before they write a slot. The
; first call of the callback copies the four slots to rt32_save and sets
; bit 6; the NMI handler copies them back when the callback returns
; (Rt32NmiRestore). Reached by `jsl` (any bank); A 16-bit in and out, X
; and Y untouched. Its own section, so a ROM without 32-bit arithmetic
; does not link it.
;------------------------------------------------------------------------------
.SECTION ".rt32_nmi_save" SUPERFREE
rt32_nmi_save:
    .ACCU 16
    php
    sep #$20
    .ACCU 8
    lda.l in_nmi_ctx
    bit #$40
    bne @done
    ora #$40
    sta.l in_nmi_ctx
    rep #$20
    .ACCU 16
    lda.l mul32_hi
    sta.l rt32_save
    lda.l div32_qh
    sta.l rt32_save+2
    lda.l div32_rl
    sta.l rt32_save+4
    lda.l div32_rh
    sta.l rt32_save+6
@done:
    plp
    rtl
.ENDS

;==============================================================================
; MultiPlayer5 Pad Reading (SUPERFREE — can be placed in any bank)
;==============================================================================

.SECTION ".reader_calls" SEMIFREE
;------------------------------------------------------------------------------
; Calls through mouse_reader / scope_reader / mplay5_reader. `jml [addr]`
; reads its 24-bit target from bank $00, where those pointers live; the
; reader's `rtl` returns to the NMI handler's `jsl`. A, X, Y and the
; widths are passed through untouched.
;------------------------------------------------------------------------------
CallMPlay5Reader:
    jml [mplay5_reader]
CallMouseReader:
    jml [mouse_reader]
CallScopeReader:
    jml [scope_reader]
.ENDS

.SECTION ".scan_mplay5" SUPERFREE

;------------------------------------------------------------------------------
; ScanMPlay5 — Read MultiPlayer5 pads 2, 3, 4
;------------------------------------------------------------------------------
; Called from NMI handler via JSL when snes_mplay5 != 0.
; Based on PVSnesLib's _ScanMPlay5 macro and SNES Development Wiki multitap
; protocol (https://snes.nesdev.org/wiki/Multitap).
;
; Reads pads 3 & 4 via bit-banging REG_JOYB ($4017) after switching the
; multitap to its second controller pair (REG_WRIO bit 7 = 0).
; Reads pad 2 from auto-joypad result (REG_JOY4L/H = $421E-$421F).
;
; REQUIRES: Auto-Joypad has finished reading.
; REQUIRES: REG_WRIO bit 7 set BEFORE VBlank starts.
;
; IN:  DB = 0, A = 8-bit
; OUT: pad_keys/pad_keysold/pad_keysdown updated for pads 2, 3, 4
;      REG_WRIO restored to $80
;      A = 8-bit, X/Y = 16-bit
;------------------------------------------------------------------------------
ScanMPlay5:
    rep #$10            ; 16-bit X/Y
.INDEX 16

    ; Save old pad state (pads 2, 3, 4)
    ldy.w pad_keys+4    ; pad_keys[2]
    sty.w pad_keysold+4
    ldy.w pad_keys+6    ; pad_keys[3]
    sty.w pad_keysold+6
    ldy.w pad_keys+8    ; pad_keys[4]
    sty.w pad_keysold+8

    sep #$20
.ACCU 8

    ; Switch multitap to second pair of controllers
    stz.w $4201         ; REG_WRIO = 0

    ; Initialize pad_keys[4] bytes to 1.
    ; After 8 rol operations, the initial 1 bit shifts out through carry,
    ; setting carry and terminating the bcc loop.
    lda #1
    sta.w pad_keys+8    ; pad_keys[4] low byte
    sta.w pad_keys+9    ; pad_keys[4] high byte

    ; Read high byte of pads 3 & 4 (bit-bang from REG_JOYB)
-       lda.w $4017     ; REG_JOYB
        lsr             ; bit 0 → carry (pad 3 data)
        rol.w pad_keys+7   ; pad_keys[3] high byte
        lsr             ; bit 1 → carry (pad 4 data)
        rol.w pad_keys+9   ; pad_keys[4] high byte
        bcc -           ; Loop until carry set (8 bits read)

    ; Read low byte of pads 3 & 4
    ; pad_keys[4] low byte still has its initial value of 1 (untouched by
    ; the high byte loop above), so it terminates after 8 iterations.
-       lda.w $4017     ; REG_JOYB
        lsr             ; bit 0 → carry (pad 3 data)
        rol.w pad_keys+6   ; pad_keys[3] low byte
        lsr             ; bit 1 → carry (pad 4 data)
        rol.w pad_keys+8   ; pad_keys[4] low byte
        bcc -           ; Loop until carry set (8 bits read)

    rep #$20
.ACCU 16

    ; Read pad 2 from auto-joypad (REG_JOY4L/H = $421E-$421F)
    lda.w $421E         ; 16-bit: JOY4H:JOY4L
    bit.w #$000F        ; Validate signature bits
    beq +
        lda.w #$0000    ; Not a standard controller
+   sta.w pad_keys+4    ; pad_keys[2]
    eor.w pad_keysold+4
    and.w pad_keys+4
    sta.w pad_keysdown+4

    ; Process pad 3 edge detection
    lda.w pad_keys+6    ; pad_keys[3]
    bit.w #$000F
    beq +
        lda.w #$0000
        sta.w pad_keys+6
+   eor.w pad_keysold+6
    and.w pad_keys+6
    sta.w pad_keysdown+6

    ; Process pad 4 edge detection
    lda.w pad_keys+8    ; pad_keys[4]
    bit.w #$000F
    beq +
        lda.w #$0000
        sta.w pad_keys+8
+   eor.w pad_keysold+8
    and.w pad_keys+8
    sta.w pad_keysdown+8

    ; Switch multitap back to first pair of controllers
    ; Ensures auto-joypad reads pads 0/1 on the next VBlank
    sep #$20
.ACCU 8
    lda #$80
    sta.w $4201         ; REG_WRIO = $80

    rtl

.ENDS

;==============================================================================
; Mouse Reading (SUPERFREE — extracted from NMI for bank $00 savings)
;==============================================================================

.SECTION ".read_mouse" SUPERFREE

;------------------------------------------------------------------------------
; ReadMouse — PVSnesLib-compatible mouse reading
;------------------------------------------------------------------------------
; Called from NMI handler via JSL when mouse_con != 0.
;
; Features:
;   - Per-frame connection detection via device signature
;   - Automatic sensitivity sync on first connection (Nintendo mouse bug)
;   - Deferred sensitivity change commands (mouseRequestChangeSensitivity)
;   - Indexed variables: X=0 for port 1, X=1 for port 2
;
; IN:  DB = 0, A = 8-bit
; OUT: Mouse state variables updated, A = 8-bit, X/Y = 16-bit
;------------------------------------------------------------------------------
ReadMouse:
    sep #$10                ; 8-bit X/Y for indexed mouse access
.INDEX 8

    ; Read port 2 first, then port 1 (PVSnesLib order)
    lda.w mouse_con
    bit #$02
    beq @skip_port2
        ldx #1
        lda.w $421A         ; REG_JOY2L (auto-joypad result)
        jsr @MouseData
@skip_port2:
    lda.w mouse_con
    bit #$01
    beq @skip_port1
        ldx #0
        lda.w $4218         ; REG_JOY1L (auto-joypad result)
        jsr @MouseData
@skip_port1:

    rep #$10                ; Restore 16-bit index
.INDEX 16
    rtl

;---------------------------------------------------------------------------
; @MouseData — Read mouse data for one port
;
; IN: A = REG_JOY1L or REG_JOY2L (auto-joypad result byte)
; IN: X = 0 (port 1) or 1 (port 2)
; KEEP: X
;
; DB = 0, D = tcc__nmi_registers (NOT ZERO)
;---------------------------------------------------------------------------
.ACCU 8
.INDEX 8
@MouseData:
    tay                     ; Save full JOY byte in Y

    ; Test if a mouse is connected (device signature in low nibble = $01)
    and #$0F
    cmp #$01
    bne @NoMouseConnected

    ; Test if mouse was connected on the previous frame
    lda.w mouseConnect,x
    beq @MouseConnectedThisFrame

    ; --- Normal frame: update buttons and displacement ---

    ; Save old buttons for edge detection
    lda.w mousePressed,x
    sta.w mousePreviousPressed,x

    ; Extract sensitivity (bits 5-4) and buttons (bits 7-6) from JOY byte
    tya                     ; Restore JOY byte
    lsr a
    lsr a
    lsr a
    lsr a
    tay                     ; Y = upper nibble >> 4
    and #$03
    sta.w mouseSensitivity,x

    tya
    lsr a
    lsr a
    sta.w mousePressed,x

    ; Edge detection: newly pressed = (cur ^ old) & cur
    eor.w mousePreviousPressed,x
    and.w mousePressed,x
    sta.w mouseButton,x

    ; Bit-bang 16 bits of displacement from controller port.
    ; $4016,x → $4016 (port 1) or $4017 (port 2).
    ; After 16 iterations: mouse_y = first 8 bits (Y displacement),
    ;                       mouse_x = last 8 bits (X displacement).
    ; Format: sign-magnitude (bit 7 = direction, bits 6-0 = magnitude).
    ;
    ; Hyperkin mouse timing: >=170 master cycles between bit reads.
    ; SlowROM: this loop is ~190 m-cycles, no extra delay needed.
    ldy #16
@disp_loop:
    lda.w $4016,x
    lsr a                   ; Bit 0 → carry
    rol.w mouse_x,x
    rol.w mouse_y,x
    nop                     ; Hyperkin compatibility delay
    nop
.ifdef FASTROM
    nop                     ; FastROM: extra delay (loop is ~30 cyc faster)
    nop
.endif
    dey
    bne @disp_loop

    ; Check for deferred sensitivity change request
    lda.w mouseRequestChangeSensitivity,x
    bne @ChangeSensitivityRequest

    rts

; Mouse was just connected this frame — sync sensitivity (Nintendo bug fix).
; The Nintendo Mouse has a bug where internal sensitivity doesn't match
; reported sensitivity on power-on. Cycling is required on first connection.
@MouseConnectedThisFrame:
    ; Restore sensitivity from last known value (survives disconnect/reconnect)
    lda.w mouseSensitivity,x
    and #$03
    jsr @SetMouseSensitivity

    ; Set mouse connected flag
    lda #1
    sta.w mouseConnect,x

    ; Clear stale deferred request
    stz.w mouseRequestChangeSensitivity,x

    ; Clear mouse state (may not be valid on connection frame)
    bra @ClearMouseState

@NoMouseConnected:
    stz.w mouseConnect,x

@ClearMouseState:
    ; Not clearing mouseSensitivity — it's used to restore on reconnect
    stz.w mouseButton,x
    stz.w mousePressed,x
    stz.w mousePreviousPressed,x
    stz.w mouse_x,x
    stz.w mouse_y,x
    rts

; Process deferred sensitivity change request.
; Protocol: $01 = cycle once, $02+ = cycle twice, $80+ = set to (value & 3).
; A = mouseRequestChangeSensitivity value
@ChangeSensitivityRequest:
    stz.w mouseRequestChangeSensitivity,x

    bmi @RequestSpecificSensitivity

    ; Send one or two cycle-sensitivity commands to the mouse
    ldy #$01
    sty.w $4016             ; Strobe ON
        dec a
        beq +
            ldy.w $4016,x   ; Extra clock read (cycle twice)
+
        ldy.w $4016,x       ; Clock read (cycle once)
    stz.w $4016             ; Strobe OFF

    rts

; A = mouseRequestChangeSensitivity (high bit set: specific target)
@RequestSpecificSensitivity:
    and #$03
    cmp.w mouseSensitivity,x
    beq @SensReturn

; Cycle through mouse sensitivity until reported matches requested.
; CAUTION: Always cycles at least once (required on first connection).
; A = requested sensitivity (0-2)
@SetMouseSensitivity:
    tay                     ; Y = target sensitivity

    ; Limit cycle-sensitivity commands to prevent infinite loop
    ; (disconnected mouse or Hyperkin mouse always reports sensitivity 0)
    lda #4
    sta.b 1                 ; DP scratch: cycle counter

@CycleLoop:
    ; Send cycle-sensitivity command: strobe ON, read, strobe OFF
    lda #$01
    sta.w $4016             ; Strobe ON
    lda.w $4016,x           ; Clock (triggers sensitivity cycle)
    stz.w $4016             ; Strobe OFF

    ; Read sensitivity bits from mouse.
    ; No Hyperkin delay needed — Hyperkin doesn't support cycle-sensitivity.

    ; Skip the first 10 bits (using A as loop counter to preserve Y)
    lda #10
@sens_skip_loop:
    bit.w $4016,x
    dec a
    bne @sens_skip_loop

    ; Read the 2 sensitivity bits
    stz.b 0                 ; DP scratch: sensitivity accumulator

    lda.w $4016,x
    lsr a
    rol.b 0

    lda.w $4016,x
    lsr a
    rol.b 0

    ; Compare read sensitivity with target (Y)
    cpy.b 0
    beq @SensReturn

    dec.b 1
    bne @CycleLoop

@SensReturn:
    rts

.ENDS

;==============================================================================
; Super Scope Reading (SUPERFREE — extracted from NMI for bank $00 savings)
;==============================================================================

.SECTION ".read_scope" SUPERFREE

;------------------------------------------------------------------------------
; ReadScope — Nintendo SHVC Scope BIOS v1.00 compatible reading
;------------------------------------------------------------------------------
; Called from NMI handler via JSL when scope_con != 0.
;
; Based on Nintendo SHVC Scope BIOS v1.00 (disassembled by Revenant).
; Reads PPU H/V latch for shot position, applies calibration offset,
; and processes buttons with hold/repeat delay logic.
;
; IN:  DB = 0, A = 8-bit
; OUT: Scope state variables updated, A = 8-bit
;------------------------------------------------------------------------------
ReadScope:
    ; Read port 2 raw data from auto-joypad and compute edge detection
    rep #$20                ; 16-bit A
.ACCU 16
    lda.w scope_port2down
    sta.w scope_port2last     ; Save previous frame
    lda $421A               ; REG_JOY2L/H (16-bit read)
    sta.w scope_port2down
    eor.w scope_port2last
    and.w scope_port2down
    sta.w scope_port2now      ; Newly pressed raw port 2

    ; Validate Super Scope signature: bits 0-7 all 1, bits 10-11 both 0
    lda.w scope_port2down
    and #$0CFF
    cmp #$00FF
    beq @scope_valid
    jmp @scope_disconnect
@scope_valid:

    ; Check PPU H/V counter latch (bit 6 of REG_STAT78)
    sep #$20                ; 8-bit A
.ACCU 8
    lda $213F               ; REG_STAT78
    and #$40
    beq @scope_no_shot

    ; --- Shot detected: read H/V position ---
    ; REG_OPHCT ($213C): 9-bit H position, read twice (low then high)
    lda $213C               ; OPHCT low byte
    sta.w scope_shothraw
    lda $213C               ; OPHCT high bit (bit 0 only)
    and #$01
    sta.w scope_shothraw+1

    ; REG_OPVCT ($213D): 9-bit V position, read twice (low then high)
    lda $213D               ; OPVCT low byte
    sta.w scope_shotvraw
    lda $213D               ; OPVCT high bit (bit 0 only)
    and #$01
    sta.w scope_shotvraw+1

    ; Apply calibration offset: adjusted = raw + center offset
    rep #$20                ; 16-bit A
.ACCU 16
    lda.w scope_shothraw
    clc
    adc.w scope_centerh
    sta.w scope_shoth
    lda.w scope_shotvraw
    clc
    adc.w scope_centerv
    sta.w scope_shotv

    ; Reset shot counter
    stz.w scope_sinceshot
    bra @scope_buttons      ; Common button processing

@scope_no_shot:
    ; --- No shot this frame ---
    rep #$20                ; 16-bit A
.ACCU 16
    inc.w scope_sinceshot

@scope_buttons:
    ; Full button processing: extract bits 15-12 (buttons) and 9-8 (flags)
    ; All buttons (Fire, Cursor, Turbo, Pause) + flags (Offscreen, Noise)
    ; are processed identically on both shot and non-shot frames.
    lda.w scope_port2down
    and #$F300              ; Keep buttons (15-12) + offscreen (9) + noise (8)
    sta.w scope_down

    ; Edge detection: newly pressed = (cur ^ last) & cur
    lda.w scope_last
    eor.w scope_down
    and.w scope_down
    sta.w scope_now

    ; Hold/repeat delay logic
    ; If buttons changed from last frame, reset hold countdown
    lda.w scope_down
    cmp.w scope_last
    bne @scope_reset_hold

    ; Same buttons held: decrement countdown
    lda.w scope_tohold
    beq @scope_held_fire     ; Already at 0 → fire held event
    dec a
    sta.w scope_tohold
    stz.w scope_held
    bra @scope_save_last

@scope_held_fire:
    ; Hold triggered: set held = down, reload with repeat delay
    lda.w scope_down
    sta.w scope_held
    lda.w scope_repdelay
    sta.w scope_tohold
    bra @scope_save_last

@scope_reset_hold:
    ; Buttons changed: reload with hold delay
    lda.w scope_holddelay
    sta.w scope_tohold
    stz.w scope_held
    bra @scope_save_last

@scope_disconnect:
    ; Invalid signature: disconnect Super Scope
    rep #$20
.ACCU 16
    stz.w scope_down
    stz.w scope_now
    stz.w scope_held
    stz.w scope_shoth
    stz.w scope_shotv
    stz.w scope_shothraw
    stz.w scope_shotvraw
    stz.w scope_sinceshot
    sep #$20
.ACCU 8
    stz.w scope_con
    rtl

@scope_save_last:
    ; Save current button state for next frame
    lda.w scope_down
    sta.w scope_last

    sep #$20
.ACCU 8
    rtl

.ENDS

;==============================================================================
; IRQ Handler
;==============================================================================

.SECTION ".irq" SEMIFREE

;------------------------------------------------------------------------------
; IrqHandler - Hardware IRQ (H/V counter, etc.)
;------------------------------------------------------------------------------
; Fires when an H/V timer IRQ is enabled (irqEnable → $4200 bits 4/5) AND
; the I flag is clear. Dispatches through irq_callback with ZERO imposed
; overhead — per-scanline handlers can't afford a fixed prologue, so the
; callback owns EVERYTHING: save/restore of any register it touches, the
; $4211 TIMEUP acknowledge read, and the final RTI. P is auto-restored by
; RTI (pushed at interrupt entry); A/X/Y/DP/DBR are NOT.
;
; Register a handler from C with irqSet() — ASM handlers
; only, see lib/include/snes/interrupt.h for the full contract.
;------------------------------------------------------------------------------
IrqHandler:
    jml [irq_callback]  ; Indirect long jump (reads pointer from bank $00 DP)

;------------------------------------------------------------------------------
; DefaultIrqHandler - installed at boot and by irqClear()
;------------------------------------------------------------------------------
; Acknowledges the IRQ and returns, preserving all registers. A spurious
; IRQ with no handler must not corrupt the interrupted C code.
;------------------------------------------------------------------------------
DefaultIrqHandler:
    rep #$20            ; 16-bit A: push both halves whatever the entry mode
    .ACCU 16
    pha
    sep #$20
    .ACCU 8
    lda $4211           ; Read TIMEUP to acknowledge the IRQ line
    rep #$20
    .ACCU 16
    pla
    rti                 ; P (incl. M/X width bits) restored from stack

.ENDS

;==============================================================================
; OAM Helper Functions
;==============================================================================
; When USE_LIB=1: oamUpdate and oam_* functions are provided by the library.
; When USE_LIB=0: Include oam_helpers.asm in your project's ASMSRC.
;
; The NMI handler calls oamUpdate if oam_update_flag is set.
; This function must be provided by either the library or oam_helpers.asm.
;==============================================================================

;==============================================================================
; Tilemap Flush (DMA tilemap buffer to VRAM)
;==============================================================================
; Called during VBlank by NMI handler when tilemap_update_flag is set.
; DMA transfers the bytes of tilemapBuffer written since the last flush —
; tilemap_dirty_lo to tilemap_dirty_hi, kept by the text module's writers
; (since 2026-10-12; 2048 bytes every time until then: 16,384 master cycles
; of VBlank for a counter that changes one row, over the 12,000 of the NMI
; budget). textFlush() marks the whole buffer. The buffer is a plain C
; global, so the linker places it in the bank $00 band below $2000 and the
; source bank below is $00 — not $7E:3000, which an older comment claimed.
; Uses DMA channel 1 to avoid conflicting with OAM on channel 0/7.
;==============================================================================

.SECTION ".tilemap_flush" SEMIFREE

; Two entries, one body. The NMI flushes on DMA channel 7, the channel of its
; OAM transfer: the general DMAs of the handler run one after the other, and
; channel 7 is the one no game may give to HDMA (hdma.h). textInit() flushes
; from the main thread on channel 0, the DMA helpers' channel, which the NMI
; never touches. Until 2026-10-17 both used channel 1, which a Super FX
; letterbox (gsuSetupHdmaBlanking) runs as HDMA: the next frame read the text
; buffer as its table and the screen stayed black (audit 1.0, 01-1).

tilemapFlush:           ; void tilemapFlush(void): main thread, channel 0
    php
    rep #$30
    .ACCU 16
    .INDEX 16
    phx
    phy
    ldx #$0000          ; channel 0 registers: $4300
    ldy #$0001          ; MDMAEN bit 0
    bra tilemapFlushOn

tilemapFlushNmi:        ; the NMI's entry, channel 7
    php
    rep #$30
    .ACCU 16
    .INDEX 16
    phx
    phy
    ldx #$0070          ; channel 7 registers: $4370
    ldy #$0080          ; MDMAEN bit 7

tilemapFlushOn:
    .ACCU 16
    .INDEX 16
    phb                 ; Save current data bank

    ; Set DBR to $00 for hardware register access
    pea $0000
    plb
    plb                 ; DBR = $00

    sep #$20            ; 8-bit A
    .ACCU 8
    lda #$80
    sta $2115           ; VMAIN: increment after high byte write

    rep #$20            ; 16-bit A
    .ACCU 16
    ; the range: nothing written since the last flush, nothing to send
    lda.w tilemap_dirty_hi
    sec
    sbc.w tilemap_dirty_lo
    beq @flush_none
    bcc @flush_none     ; lo above hi: the reset state, or a writer's mistake
    sta $4305,x         ; DMA size: the bytes of the range

    ; VRAM word address = tilemap_vram_addr + lo / 2
    lda.w tilemap_dirty_lo
    lsr a
    clc
    adc.w tilemap_vram_addr
    sta $2116           ; VMADDL/H: VRAM word address

    ; word write mode (2 regs write once: VMDATAL+VMDATAH)
    lda #$1801          ; Mode 01 (ab), target $18 (VMDATAL)
    sta $4300,x

    ; Source address = tilemap_src_addr (set by textInit in C) + lo
    lda.w tilemap_src_addr
    clc
    adc.w tilemap_dirty_lo
    sta $4302,x         ; DMA source address (low word)

    ; the range is sent: reset it (the NMI is not interrupted, so no
    ; write can land between the DMA and this)
    lda #$FFFF
    sta.w tilemap_dirty_lo
    stz.w tilemap_dirty_hi

    sep #$20            ; 8-bit A
    .ACCU 8
    lda #$00            ; Bank $00 (WRAM mirror, buffer always < $2000)
    sta $4304,x         ; DMA source bank

    tya                 ; the channel's MDMAEN bit
    sta $420B

@flush_none:
    plb                 ; Restore data bank
    rep #$30
    .ACCU 16
    .INDEX 16
    ply
    plx
    plp
    rtl                 ; Return long (called with JSL)

.ENDS

;==============================================================================
; Note on C Code Placement
;==============================================================================
; The compiler generates data accesses using `lda.l $0000,x` which reads from
; bank $00. In both LoROM and HiROM modes, bank $00:$8000-$FFFF contains ROM.
; C code sections use SUPERFREE and will be placed in available ROM space.
; In LoROM their labels carry .BASE $80 (memmap.inc, hdr.asm): the code
; runs from the mirror that FastROM speeds up, and `lda.l $0000,x` still
; names bank $00, whose low 8 KB is the same WRAM.
;==============================================================================

;==============================================================================
; SA-1 Boot Stub (included only for SA-1 builds)
;==============================================================================

.include "project_sa1_boot.asm"

;==============================================================================
; External References
;==============================================================================
; Note: main() is defined in the compiled C code that follows this file.
; oamUpdate is provided by either the library or oam_helpers.asm.

.ifdef SUPERFX
;==============================================================================
; gsu_nmi_blob — the NMI that runs while the GSU owns the Game Pak
;==============================================================================
; Linked in the RAM code window (RAM_CODE_SIZE; the Super FX build adds the
; SDK's share, make/common.mk) and entered from the $0108 WRAM stub (phase
; A). Until 2026-09-29 it was a position-independent blob copied by hand to
; $7E:gsu_nmi_wram. Every data reference is to WRAM or an I/O register,
; never to the Game Pak.
;
; Flag clear (the usual case): pop what it pushed and JML to NmiHandler —
; one flag test more per NMI than before, in Super FX builds only.
;
; Flag set (a GSU job is running): the CPU cannot fetch ROM, so the handler
; does only what needs no ROM code and no Game Pak data —
;   - acknowledge the NMI ($4210) and advance frame_count, so game time does
;     not stop during a job (before 2026-09-25 gsuLaunch disabled NMI and one
;     VBlank in three was lost in superfx_3d: frame_count 400 at frame 600);
;   - upload OAM if the main thread flagged it (oamMemory is WRAM).
; Everything else is DEFERRED, not lost: the tilemap and scroll dirty flags,
; the user callback, the pads and the mouse/scope are all ROM code or depend
; on the main thread's WaitForVBlank handshake, and the next ROM NMI after
; the job does them. vblank_flag is not touched: the main thread is parked in
; gsuLaunch's WRAM loop, not in WaitForVBlank.
;==============================================================================
.SECTION "ram_code.gsu_interrupts" SLOT "ROM" BASE $7D APPENDTO ".ram_code"   ; the slot by name: the default slot 0 drew WLA's "SLOT number 0 / SLOT with starting address 0" warning (2026-10-04)
gsu_nmi_blob:
    rep #$30
    .ACCU 16
    .INDEX 16
    pha
    lda.l gsu_owns_cart
    and #$00FF
    bne @gsu_owned
    pla
    jml NmiHandler
@gsu_owned:
    phx
    phy
    phd
    phb
    pea $0000
    plb
    plb                     ; DB = $00: I/O and the low-WRAM mirror
    sep #$20
    .ACCU 8
    lda.w $4210             ; acknowledge NMI
    rep #$20
    .ACCU 16
    inc.w frame_count
    sep #$20
    .ACCU 8
    lda.w oam_update_flag
    beq @oam_done
    stz.w oam_update_flag
    rep #$20
    .ACCU 16
    stz.w $2102             ; OAMADD = 0
    lda.w #$0400
    sta.w $4370             ; ch7: mode 0, B-bus $04 (OAMDATA)
    lda.w #oamMemory
    sta.w $4372
    sep #$20
    .ACCU 8
    lda.b #:oamMemory
    sta.w $4374
    rep #$20
    .ACCU 16
    lda.w #$0220
    sta.w $4375             ; 544 bytes
    sep #$20
    .ACCU 8
    lda.b #$80
    sta.w $420B             ; MDMAEN ch7
@oam_done:
    ; the presentation step (gsuPresent): the frame queued before the job
    ; keeps moving to VRAM while the GSU draws the next one
    jsl gsu_present_step
    rep #$30
    .ACCU 16
    .INDEX 16
    plb
    pld
    ply
    plx
    pla
    rti

; gsu_irq_blob — the IRQ entry, reached from the $010C WRAM stub (2026-09-26;
; until then that stub pointed at IrqHandler in ROM, which a job makes
; unreadable).
;
; First, the GSU's own IRQ on STOP (CFGR bit 7 clear): SFR bit 15 says it is
; the source and reading SFR's high byte resets it (Nintendo dev manual Book
; II §5.4.2, chunk a938cb6359382bbd; fullsnes SFR/CFGR). It is acknowledged
; and counted here, never passed on: the user's IRQ handler only knows the
; H/V timer, and before 2026-09-27 a job started with the IRQ unmasked and
; the I flag clear re-entered this IRQ forever (it reached IrqHandler, whose
; $4211 read does not reset the GSU's flag). If the timer fired at the same
; time, its line is still asserted after the RTI and the IRQ comes straight
; back, this time for the timer.
;
; Then the timer: flag clear, straight to IrqHandler and the user's handler;
; flag set, the handler is ROM code, so acknowledge ($4211 TIMEUP) and return.
gsu_irq_blob:
    rep #$30
    .ACCU 16
    .INDEX 16
    pha
    sep #$20
    .ACCU 8
    lda.l $003031           ; SFR high byte: bit 7 = GSU IRQ on STOP (read resets it)
    bmi @irq_gsu_stop
    lda.l gsu_owns_cart
    bne @irq_gsu_owned
    rep #$20
    .ACCU 16
    pla
    jml IrqHandler
@irq_gsu_stop:
    .ACCU 8
    lda.l gsu_stop_irqs
    inc a
    sta.l gsu_stop_irqs
    rep #$20
    .ACCU 16
    pla
    rti
@irq_gsu_owned:
    .ACCU 8
    lda.l $004211           ; TIMEUP: acknowledge an H/V-timer IRQ
    rep #$20
    .ACCU 16
    pla
    rti

; gsu_rti_blob — BRK and COP land here (stubs $0100 / $0104): their ROM
; handler is a bare RTI, which a job would make unreadable too.
gsu_rti_blob:
    rti
.ENDS
.endif
