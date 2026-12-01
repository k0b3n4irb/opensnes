;==============================================================================
; OpenSNES Object Engine
;==============================================================================
;
; Game object engine with physics, collision detection, and type-based dispatch.
; Uses a workspace pattern for C callback access (objWorkspace, behind the
; object pool in Bank $7E).
;
; Based on: PVSnesLib object engine by Alekmaul
; Slope management: Nub1604
; License: zlib (compatible with MIT)
;
;==============================================================================

.ifdef SA1
.include "memmap_sa1.inc"
.else
.ifdef HIROM
.include "memmap_hirom.inc"
.else
.include "memmap.inc"
.endif
.endif

;------------------------------------------------------------------------------
; Constants
;------------------------------------------------------------------------------

.DEFINE OB_NULL             $FFFF
.DEFINE OB_ID_NULL          $0000

.DEFINE OB_MAX              80
.DEFINE OB_TYPE_MAX         64
.DEFINE OB_SIZE             64

.DEFINE OB_SCR_XLR_CHK      -64
.DEFINE OB_SCR_XRR_CHK      320
.DEFINE OB_SCR_YLR_CHK      -64
.DEFINE OB_SCR_YRR_CHK      288

.DEFINE OB_SCR_XLE_CHK      -32
.DEFINE OB_SCR_XRI_CHK      256
.DEFINE OB_SCR_YLE_CHK      -32
.DEFINE OB_SCR_YRI_CHK      224

.DEFINE T_SOLID             $FF00
.DEFINE T_LADDER            $0001
.DEFINE T_FIRES             $0002
.DEFINE T_SPIKE             $0004
.DEFINE T_PLATE             $0008
.DEFINE T_SLOPES            $0020

.DEFINE ACT_CLIMB           $2000
.DEFINE ACT_DIE             $4000
.DEFINE ACT_BURN            $8000

.DEFINE GRAVITY             41
.DEFINE MAX_Y_VELOCITY      (10*256)
.DEFINE FRICTION            $10
; FRICTION1D ($0100) was defined here and never used, in PVSnesLib as well:
; objCollidMap1D has no friction of its own. It is now opt-in through
; objInitFriction1D() / objfriction1d, 0 (off) by default.

;------------------------------------------------------------------------------
; Object structure (64 bytes)
;------------------------------------------------------------------------------

.STRUCT t_objs
prev            DW
next            DW
type            DB
nID             DB
sprnum          DW
sprid3216       DW
sprblk3216      DW
sprflip         DB
sprpal          DB
sprframe        DW
xpos            DSB 3
ypos            DSB 3
xofs            DW
yofs            DW
width           DW
height          DW
xmin            DW
xmax            DW
xvel            DW
yvel            DW
tilestand       DW
tileabove       DW
tilesprop       DW
tilebprop       DW
action          DW
status          DB
tempo           DB
count           DB
dir             DB
parentID        DW
hitpoints       DB
sprrefresh      DB
onscreen        DB
objnotused      DSB 7
.ENDST

;------------------------------------------------------------------------------
; Compile-time struct layout assertions
; If these fail, the C header (object.h) and ASM struct are out of sync.
;------------------------------------------------------------------------------
.ASSERT _sizeof_t_objs == 64
.ASSERT t_objs.xpos == 16
.ASSERT t_objs.ypos == 19
.ASSERT t_objs.xvel == 34
.ASSERT t_objs.yvel == 36
.ASSERT t_objs.action == 46
.ASSERT t_objs.type == 4
.ASSERT t_objs.sprnum == 6
.ASSERT t_objs.width == 26
.ASSERT t_objs.height == 28
.ASSERT t_objs.status == 48
.ASSERT t_objs.onscreen == 56

;------------------------------------------------------------------------------
; oambuffer structure offsets (must match sprite_dynamic.asm)
;------------------------------------------------------------------------------
.EQU OAM_OAMREFRESH        7

;------------------------------------------------------------------------------
; RAM - Bank $00 (workspace + small vars, C-accessible)
;------------------------------------------------------------------------------

.RAMSECTION ".obj_bank00" BANK 0 SLOT 1

obj_current_id        DW                          ; return value of objNew
obj_ptr          DW                          ; current object offset
obj_kill_flag       DB                          ; set to 1 to kill current object

.ENDS

;------------------------------------------------------------------------------
; RAM - Bank $7E (bulk data, NOT C-accessible)
;------------------------------------------------------------------------------

.RAMSECTION ".obj_bank7e" BANK $7E SLOT 2

objbuffers      INSTANCEOF t_objs OB_MAX    ; object struct array (80 * 64 = 5120 bytes)
; The workspace C callbacks read and write (`FAR t_objs objWorkspace`,
; object.h). It sits right behind the pool ON PURPOSE (since 2026-10-09):
; it is "slot OB_MAX" to every `objbuffers.1.field,x`, so the collision
; routines work on it in place (OBJ_ENTER / OBJ_LEAVE below) instead of
; copying it to its slot and back. In bank $00 until then, and each of those
; calls cost two 60-byte block moves — devtools/twinbench measured 25,000
; master cycles a frame of copies in demos/platform_objects.
objWorkspace    INSTANCEOF t_objs
objactives      DSW OB_TYPE_MAX             ; active object list heads

objfctinit      DSB 4*OB_TYPE_MAX           ; init function pointers
objfctupd       DSB 4*OB_TYPE_MAX           ; update function pointers
objfctref       DSB 4*OB_TYPE_MAX           ; refresh function pointers

objtmpbuf       DSW (OB_MAX*5)+1            ; temporary buffer for object loading

objunused       DW                          ; head of unused object list
objnewid        DW                          ; new id for last object
objnextid       DB                          ; each new object gets unique nID

objfctcall      DSB 2                       ; low address for C function call
objfctcallh     DSB 2                       ; high address for C function call

objcidx         DW                          ; index of current object in loop

objgravity      DW                          ; gravity value
objfriction     DW                          ; friction value
objfriction1d   DW                          ; objCollidMap1D friction, 0 = none

objneedrefresh  DB                          ; 1 if global sprite refresh needed

objwsowner      DW                          ; byte offset of the slot objWorkspace
                                            ; currently mirrors, $FFFF = none
                                            ; (see the sync macros below)

objtmp1         DW                          ; temporary vars
objtmp2         DW
objtmp3         DW
objtmp4         DW

.ENDS

;==============================================================================
; Block Copy Safety Macros
;==============================================================================
.include "blockcopy.inc"

;==============================================================================
; Workspace Sync Macros
;==============================================================================
; These copy 64 bytes between objWorkspace and a slot of objbuffers (both in
; Bank $7E since 2026-10-09).
; X must contain the byte offset into objbuffers on entry.
; Implemented as macros because SUPERFREE sections may be placed in different
; banks, and jsr can't cross bank boundaries. phb/plb preserves DBR since
; MVN changes it to the destination bank.
;==============================================================================

; SYNC_TO_WORKSPACE: objbuffers[X] → objWorkspace
; X = byte offset into objbuffers (preserved)
.MACRO SYNC_TO_WORKSPACE
    ; OWNER-TRACKED since 2026-09-18. There is one workspace, and it used to
    ; be copied back blindly into whichever slot the engine was iterating —
    ; so a callback that looked at another object (objGetPointer, objNew,
    ; objKill all reload the workspace) returned with the OTHER object's 64
    ; bytes written over its own slot: an entity that silently became a copy
    ; of another. objwsowner records which slot the workspace mirrors; before
    ; it is reloaded its contents are flushed to that owner, so edits made
    ; before the peek survive, and every write-back goes to the owner rather
    ; than to whatever index the caller had in X.
    phb                         ; save DBR (MVN will change it)
    phx
    phy

    rep #$30
    lda.l objwsowner
    cmp #$FFFF
    beq _stw_load\@             ; nothing to flush
    ; No shortcut when X is the owner itself (2026-09-20): the workspace may
    ; hold edits made since the last load — objNew, then objGetPointer on the
    ; same object, then field writes, then objUpdateAll — and skipping the
    ; flush reloaded the slot over them. The redundant 64-byte copy is cheaper
    ; than an edit that silently vanishes (libtest vector r_obj_cobj_no).
    clc
    adc #objbuffers.w + 4
    tay                         ; Y = owner's addr in Bank $7E, past the links
    ldx #objWorkspace.w + 4
    lda #OB_SIZE - 5
    mvn $7E, $7E                ; flush: workspace -> owner, bytes 4..63

_stw_load\@:
    lda 3,s                     ; X as pushed above (Y at 1,s, X at 3,s)
    sta.l objwsowner
    clc
    adc #objbuffers.w
    tax                         ; X = source addr in Bank $7E

    ldy #objWorkspace.w         ; Y = dest addr

    lda #OB_SIZE - 1            ; A = byte count - 1
    mvn $7E, $7E                ; slot -> workspace

    ply
    plx
    plb                         ; restore DBR
.ENDM

; SYNC_FROM_WORKSPACE: objWorkspace → the slot it mirrors
; Bytes 4..63 only, in both macros (2026-09-20): the first two words are the
; active-list links (next, prev), which objNew and objKill rewrite IN THE
; SLOT while the workspace still holds the copy taken at load time. Writing
; the copy back put a stale link over the engine's — objNew of a second
; object then unlinked the first (libtest r_obj_refresh saw one object where
; two were active). The links are engine-private; the write-back never
; carries them.
; X = the slot the caller believes it is writing (preserved). The copy goes
; to objwsowner, not to X: in well-formed use they are the same slot, and when
; they are not (a callback left another object in the workspace) the owner is
; the only destination that does not corrupt anything. With no owner — a
; failed objNew, a killed object — nothing is written. The owner is cleared
; afterwards: slot and workspace agree, so the next load need not flush.
.MACRO SYNC_FROM_WORKSPACE
    phb                         ; save DBR (MVN will change it)
    phx
    phy

    rep #$30
    lda.l objwsowner
    cmp #$FFFF
    beq _sfw_done\@
    clc
    adc #objbuffers.w + 4
    tay                         ; Y = dest addr in Bank $7E, past the links

    ldx #objWorkspace.w + 4     ; X = source addr, past the links

    lda #OB_SIZE - 5            ; A = byte count - 1 (bytes 4..63)
    mvn $7E, $7E                ; workspace -> slot

    lda #$FFFF
    sta.l objwsowner

_sfw_done\@:
    ply
    plx
    plb                         ; restore DBR
.ENDM

;==============================================================================
; In-place work on the workspace
;==============================================================================
; For a routine C calls from a callback (objCollidMap and its kin, objUpdateXY)
; on the object the workspace mirrors — the usual case: the engine loaded it
; before the callback. The routine then indexes the workspace itself, as the
; slot behind the pool, and no byte is copied. On any other object it works as
; before: flush the workspace to its owner, work on the slot, reload.
; DBR must be $7E, A and X/Y 16-bit. The routines these serve touch no link
; field (bytes 0-3), which is what the workspace's copy of them is stale for.
.DEFINE OBJ_WS_OFS OB_MAX*OB_SIZE

; X = byte offset of the slot asked for. Out: X = the offset to index with.
.MACRO OBJ_ENTER
    cpx.w objwsowner
    bne _oe_slot\@
    ldx #OBJ_WS_OFS
    bra _oe_go\@
_oe_slot\@:
    SYNC_FROM_WORKSPACE
_oe_go\@:
.ENDM

; X = the offset OBJ_ENTER gave.
.MACRO OBJ_LEAVE
    cpx #OBJ_WS_OFS
    beq _ol_done\@
    SYNC_TO_WORKSPACE
_ol_done\@:
.ENDM

;==============================================================================
; CODE SECTION 0 - Core object functions
;==============================================================================

.SECTION ".objects0_text" SUPERFREE

.accu 16
.index 16
.16bit

;------------------------------------------------------------------------------
; void objInitEngine(void)
;------------------------------------------------------------------------------
objInitEngine:
    php
    phb
    phx
    phy

    sep #$20
    lda #$7e
    pha
    plb

    rep #$20
    ldx #0

_oieR0:
    stz objbuffers,x
    inx
    inx
    txa
    cmp #(OB_SIZE*(OB_MAX))
    bne _oieR0

    lda #$0000
    ldy #$0001

_oieR1:
    tax
    stz objbuffers.1.nID,x
    tya
    sta objbuffers.1.next,x
    txa
    cmp #(OB_SIZE*(OB_MAX-2))
    beq _oieR2
    iny
    clc
    adc #OB_SIZE
    bra _oieR1

_oieR2:
    tya
    asl a
    asl a
    asl a
    asl a
    asl a
    asl a
    tax
    lda #OB_NULL
    sta objbuffers.1.next,x
    stz objunused

    ldx #(2*(OB_TYPE_MAX-1))
_oieR3:
    sta objactives,x
    dex
    dex
    bne _oieR3
    sta objactives,x

    stz.w objnewid
    stz.w obj_current_id

    sep #$20
    lda #$1
    sta objnextid

    rep #$20
    lda #GRAVITY
    sta objgravity
    lda #FRICTION
    sta objfriction
    stz objfriction1d                       ; top-down friction is opt-in
    lda #$FFFF
    sta.l objwsowner                        ; the workspace mirrors nothing yet

    ply
    plx
    plb
    plp

    rtl

;------------------------------------------------------------------------------
; void objInitGravity(u16 objgravity, u16 objfriction)
;------------------------------------------------------------------------------
objInitGravity:
    php
    phb

    sep #$20
    lda #$7e
    pha
    plb

    ; cproc L-to-R: friction (param 2) at SP+6, gravity (param 1) at SP+8
    rep #$20
    lda 8,s                                 ; gravity (param 1)
    sta objgravity
    lda 6,s                                 ; friction (param 2)
    sta objfriction

    plb
    plp

    rtl

;------------------------------------------------------------------------------
; void objInitFriction1D(u16 friction)
; Opt-in deceleration for objCollidMap1D, applied to BOTH axes each call.
; 0 (the objInitEngine default) keeps the PVSnesLib behaviour: none.
;------------------------------------------------------------------------------
objInitFriction1D:
    php
    phb

    sep #$20
    lda #$7e
    pha
    plb

    rep #$20
    lda 6,s                                 ; friction (param 1)
    sta objfriction1d

    plb
    plp

    rtl

;------------------------------------------------------------------------------
; void objInitFunctions(u8 objtype, void *initfct, void *updfct, void *reffct)
; Stack: 5 6-9 10-13 14-16
;------------------------------------------------------------------------------
objInitFunctions:
    php
    phb

    phx

    sep #$20
    lda #$7e
    pha
    plb

    ; Stack map, rewritten 2026-09-18. Pointers are FOUR-byte slots since
    ; chantier A6, and the compiler pushes `pea.w :fn` then `pea.w fn` for
    ; each one — so every offset below moved, and the bank byte we used to
    ; invent is now handed to us. Verified against the emitted caller:
    ;
    ;     pea.w 0 / pea.w :init / pea.w init / pea.w :upd / pea.w upd
    ;     / pea.w :ref / pea.w ref / jsl objInitFunctions   (14 arg bytes)
    ;
    ; After php+phb+phx (4) and the 3-byte JSL return, args start at 8,s,
    ; last pushed first:
    ;   8,s ref addr   10,s ref bank   12,s upd addr   14,s upd bank
    ;  16,s init addr  18,s init bank  20,s type
    ;
    ; The old map read type from the update callback's bank byte, so this
    ; routine stored garbage — which is why both examples registered their
    ; callbacks with hand-written asm instead.
    lda 20,s                                ; type (param 1, u8 in a 2-byte slot)
    rep #$20
    .ACCU 16
    and #$00ff
    asl a
    asl a
    tax

    lda 16,s                                ; init function — address
    sta objfctinit,x
    lda 12,s                                ; update function — address
    sta objfctupd,x
    lda 8,s                                 ; refresh function — address
    sta objfctref,x

    ; …and the bank byte of each, as the caller pushed it.
    sep #$20
    .ACCU 8
    lda 18,s                                ; init function — bank
    sta objfctinit+2,x
    lda 14,s                                ; update function — bank
    sta objfctupd+2,x
    lda 10,s                                ; refresh function — bank
    sta objfctref+2,x

    plx
    plb
    plp
    rtl

;------------------------------------------------------------------------------
; u16 objNew(u8 objtype, u16 x, u16 y)
; cproc L-to-R: y(p3) SP+10, x(p2) SP+12, type(p1) SP+14
;------------------------------------------------------------------------------
objNew:
    php
    phb

    phx
    phy

    sep #$20
    lda #$7e
    pha
    plb

    lda 14,s                                ; type (param 1)

    rep #$20
    and #$00ff
    cmp #OB_TYPE_MAX                        ; 64 types: a larger id indexed past objtypes (until 2026-10-04)
    bcs _oiN0
    asl a
    tay

    lda objunused
    cmp #OB_NULL
    beq _oiN0
    bra _oiN1

_oiN0:
    lda #OB_ID_NULL
    sta tcc__r0
    jmp _oiNEnd

_oiN1:
    sta objnewid
    asl a
    asl a
    asl a
    asl a
    asl a
    asl a
    tax
    lda objbuffers.1.next,x
    sta objunused

    lda #OB_NULL
    sta objbuffers.1.prev,x
    lda objactives,y
    sta objbuffers.1.next,x

    phx
    cmp #OB_NULL
    beq _oiN2
    asl a
    asl a
    asl a
    asl a
    asl a
    asl a
    tax
    lda objnewid
    sta objbuffers.1.prev,x

_oiN2:
    lda objnewid
    sta objactives,y
    plx

    sep #$20
    lda 14,s                                ; type (param 1)
    sta objbuffers.1.type,x
    lda objnextid
    sta objbuffers.1.nID,x
    inc a
    bne _oiN3
    inc a
_oiN3:
    sta objnextid

    rep #$20
    lda 12,s                                ; x (param 2)
    sta objbuffers.1.xpos+1,x
    lda 10,s                                ; y (param 3)
    sta objbuffers.1.ypos+1,x

    sep #$20
    lda objbuffers.1.nID,x

    rep #$20
    and #$00ff
    xba
    clc
    adc objnewid
    sta tcc__r0
    sta.l obj_current_id

    ; Copy new object to workspace for init callback access
    SYNC_TO_WORKSPACE

    ; Restore return value in A (SYNC_TO_WORKSPACE clobbers A via MVN).
    ; cc65816 calling convention: return value in A register.
    rep #$20
    lda.l tcc__r0

_oiNEnd:
    ply
    plx
    plb
    plp

    rtl

;------------------------------------------------------------------------------
; Long call to C function via stored pointer
;------------------------------------------------------------------------------
jslcallfct:
    sep #$20
    lda.l objfctcall + 2
    pha
    rep #$20
    lda.l objfctcall
    dec a
    pha
    rtl

;------------------------------------------------------------------------------
; void objGetPointer(u16 objhandle)
;------------------------------------------------------------------------------
objGetPointer:
    php
    phb

    phx
    phy

    sep #$20
    lda #$7e
    pha
    plb

    rep #$20
    lda 10,s                                ; handle (5+1+2+2)
    xba
    and #$00ff

    sta.l obj_ptr
    lda 10,s
    and #$00ff
    tax
    inx
    asl a
    asl a
    asl a
    asl a
    asl a
    asl a
    tay
    sep #$20
    lda objbuffers.1.nID,y
    rep #$20
    and #$00ff
    clc
    cmp.l obj_ptr
    beq _oigp1

    ldx #0
_oigp1:
    txa
    sta.l obj_ptr

    ; If valid, copy to workspace
    beq _oigp2
    tya                                     ; Y = byte offset
    tax
    SYNC_TO_WORKSPACE

_oigp2:
    lda.l obj_ptr                            ; return value (u16): slot + 1, or 0
    ply
    plx
    plb
    plp
    rtl

;------------------------------------------------------------------------------
; void objKill(u16 objhandle)
;------------------------------------------------------------------------------
objKill:
    php
    phb

    phx
    phy

    sep #$20
    lda #$7e
    pha
    plb

    rep #$20
    lda 10,s                                ; handle (5+1+2+2)
    pha
    jsl objGetPointer
    pla

    lda.l obj_ptr
    bne _oik1
    brl _oikend

_oik1:
    dec a
    asl a
    asl a
    asl a
    asl a
    asl a
    asl a
    tax
    sta.l obj_ptr

    lda objbuffers.1.prev,x

    cmp #OB_NULL
    bne _oik2

    sep #$20
    lda objbuffers.1.type,x
    rep #$20
    and #$00ff
    asl a
    tay
    lda objbuffers.1.next,x
    sta objactives,y

    cmp #OB_NULL
    beq _oik3

    asl a
    asl a
    asl a
    asl a
    asl a
    asl a
    tax
    lda #OB_NULL
    sta objbuffers.1.prev,x
    bra _oik3

_oik2:
    lda objbuffers.1.next,x
    tay
    lda objbuffers.1.prev,x
    asl a
    asl a
    asl a
    asl a
    asl a
    asl a
    tax
    tya
    sta objbuffers.1.next,x

    cmp #OB_NULL
    beq _oik3

    ldx.w obj_ptr
    lda objbuffers.1.prev,x
    tay
    lda objbuffers.1.next,x
    asl a
    asl a
    asl a
    asl a
    asl a
    asl a
    tax
    tya
    sta objbuffers.1.prev,x

_oik3:
    ldx.w obj_ptr
    lda objunused
    sta objbuffers.1.next,x
    lda 10,s
    and #$00ff
    sta objunused

    ldy #4
_oik4:
    stz objbuffers.1.type,x
    inx
    inx
    iny
    iny
    cpy #OB_SIZE
    bne _oik4

_oikend:
    ; The workspace still holds the dead object's bytes: disown it, or the
    ; next load would flush them into a slot that is back on the free list.
    rep #$20
    .ACCU 16
    lda #$FFFF
    sta.l objwsowner
    ply
    plx
    plb
    plp

    rtl

;------------------------------------------------------------------------------
; void objKillAll(void)
;------------------------------------------------------------------------------
objKillAll:
    php
    phb

    phx
    phy

    sep #$20
    lda #$7e
    pha
    plb

    rep #$20
    ldy #$0000

_oikal1:
    lda objactives,y
_oikal2:
    sta objcidx
    cmp #OB_NULL
    beq _oikal3
    asl a
    asl a
    asl a
    asl a
    asl a
    asl a
    tax
    lda objbuffers.1.next,x
    pha

    sep #$20
    lda objbuffers.1.nID,x
    rep #$20
    and #$00ff
    xba
    clc
    adc objcidx
    pha
    jsl objKill
    pla

    pla
    bra _oikal2

_oikal3:
    iny
    iny
    cpy #OB_TYPE_MAX*2
    bne _oikal1

    stz.w objnewid
    stz.w obj_current_id
    ; objunused is NOT reset here (fixed 2026-09-19). objKill pushes every
    ; slot it frees onto the free list, so after the loop the list is already
    ; complete and objunused is its head. The old `stz objunused` forced the
    ; head back to slot 0: every slot chained AHEAD of slot 0 — any slot freed
    ; after it — became unreachable, and the pool shrank on each level change.

    rep #$20
    .ACCU 16
    lda #$FFFF
    sta.l objwsowner                        ; every slot is gone

    sep #$20
    .ACCU 8
    lda #$1
    sta objnextid

    ply
    plx
    plb
    plp
    rtl

;------------------------------------------------------------------------------
; objOamRefreshAll - internal: mark all sprites for refresh
;------------------------------------------------------------------------------
objOamRefreshAll:
    php
    phx

    ldx #$0000
_oora:
    sep #$20
    lda #$1
    sta oambuffer + OAM_OAMREFRESH,x
    rep #$20
    txa
    clc
    adc #16                                 ; 16 bytes per oambuffer entry
    tax
    cmp #128*16
    bne _oora

    plx
    plp
    rts

;------------------------------------------------------------------------------
; void objUpdateAll(void)
;------------------------------------------------------------------------------
objUpdateAll:
    php
    phb

    phx
    phy

    sep #$20
    lda #$7e
    pha
    plb

    stz objneedrefresh

    rep #$20
    ; Flush a pending workspace edit BEFORE the pass writes slot fields
    ; itself (onscreen, the refresh flags): a flush that came later put the
    ; workspace's stale copy of those fields back over the engine's fresh
    ; ones (2026-09-20; libtest vector r_obj_refresh).
    SYNC_FROM_WORKSPACE
    ldx #$0000

_oiual1:
    lda objactives,x
    phx
_oiual10:
    sta objcidx
    cmp #OB_NULL
    bne _oiual3
    brl _oiual2
_oiual3:
    asl a
    asl a
    asl a
    asl a
    asl a
    asl a
    tax

    lda objbuffers.1.next,x
    pha

    lda objbuffers.1.xpos+1,x
    sec
    sbc.l map_cam_x

    cmp.w #OB_SCR_XRR_CHK
    bcc _oiual3y
    cmp.w #OB_SCR_XLR_CHK
    bcc _oiual3y1

_oiual3y:
    lda objbuffers.1.ypos+1,x
    sec
    sbc.l map_cam_y

    cmp.w #OB_SCR_YRR_CHK
    bcc _oiual32
    cmp.w #OB_SCR_YLR_CHK
    bcs _oiual32

_oiual3y1:
    jmp _oial4

_oiual32:
    lda objbuffers.1.xpos+1,x
    sec
    sbc.l map_cam_x
    cmp.w #OB_SCR_XRI_CHK
    bcc _oiual3sy
    cmp.w #OB_SCR_XLE_CHK
    bcc _oiual3sy1

_oiual3sy:
    lda objbuffers.1.ypos+1,x
    sec
    sbc.l map_cam_y

    cmp.w #OB_SCR_YRI_CHK
    bcc _oiuals32
    cmp.w #OB_SCR_YLE_CHK
    bcs _oiuals32

_oiual3sy1:
    sep #$20
    lda objbuffers.1.onscreen,x
    beq _oiual3sy11
    stz objbuffers.1.onscreen,x
    lda objneedrefresh
    bne _oiual3sy11
    lda #1
    sta objneedrefresh
    jsr objOamRefreshAll

_oiual3sy11:
    bra _oiual321

_oiuals32:
    sep #$20
    lda objbuffers.1.onscreen,x
    bne _oiual321
    lda #$1
    sta objbuffers.1.onscreen,x
    lda objneedrefresh
    bne _oiual321
    lda #1
    sta objneedrefresh
    jsr objOamRefreshAll
_oiual321:
    ; --- WORKSPACE PATTERN: copy object to workspace before C callback ---
    SYNC_TO_WORKSPACE

    lda objbuffers.1.type,x
    rep #$20
    and #$00ff
    asl a
    asl a
    tay

    lda objfctupd,y
    sta objfctcall
    lda objfctupd+2,y
    sta objfctcallh

    ; A type nobody registered has a zero pointer, and dispatching it jumped
    ; to $00:0000 (guard added 2026-09-18). An object without an update
    ; callback simply is not updated.
    and #$00ff                              ; bank byte (the 4th byte is padding)
    ora objfctcall
    bne _oiual_call
    sep #$20
    stz.w obj_kill_flag
    rep #$20
    bra _oiual_nocall
_oiual_call:

    lda objcidx
    pha

    sep #$20
    stz.w obj_kill_flag
    jsl jslcallfct
    rep #$20
    pla
_oiual_nocall:

    ; --- WORKSPACE PATTERN: copy workspace back to object after callback ---
    lda objcidx
    asl a
    asl a
    asl a
    asl a
    asl a
    asl a
    tax
    SYNC_FROM_WORKSPACE

    sep #$20
    lda.l obj_kill_flag
    beq _oial4

_oial41:
    rep #$20
    lda objcidx
    asl a
    asl a
    asl a
    asl a
    asl a
    asl a
    tax
    sep #$20
    stz objbuffers.1.onscreen,x
    lda objbuffers.1.nID,x
    rep #$20
    and #$00ff
    xba
    clc
    adc objcidx
    pha
    jsl objKill
    pla

    sep #$20
    lda objneedrefresh
    bne _oial4
    lda #1
    sta objneedrefresh
    jsr objOamRefreshAll

_oial4:
    rep #$20
    pla
    brl _oiual10

_oiual2:
    plx
    inx
    inx
    cpx #OB_TYPE_MAX*2
    beq _oiuaend
    brl _oiual1

_oiuaend:
    ply
    plx
    plb
    plp
    rtl

;------------------------------------------------------------------------------
; void objRefreshAll(void)
;------------------------------------------------------------------------------
objRefreshAll:
    php
    phb

    phx
    phy

    sep #$20
    lda #$7e
    pha
    plb

    stz objneedrefresh

    rep #$20
    ; Flush a pending workspace edit BEFORE the pass writes slot fields
    ; itself (onscreen, the refresh flags): a flush that came later put the
    ; workspace's stale copy of those fields back over the engine's fresh
    ; ones (2026-09-20; libtest vector r_obj_refresh).
    SYNC_FROM_WORKSPACE
    ldx #$0000

_oiral1:
    lda objactives,x
    phx
_oiral10:
    sta objcidx
    cmp #OB_NULL
    bne _oiral3
    brl _oiral2
_oiral3:
    asl a
    asl a
    asl a
    asl a
    asl a
    asl a
    tax

    lda objbuffers.1.next,x
    pha

    sep #$20
    lda objbuffers.1.onscreen,x
    bne _oiral32

    rep #$20
    brl _oiral31                            ; brl: the owner-tracked sync macros
                                            ; grew this span past a short branch

_oiral32:
    ; --- WORKSPACE PATTERN: copy to workspace before refresh callback ---
    SYNC_TO_WORKSPACE

    lda objbuffers.1.type,x
    rep #$20
    and #$00ff
    asl a
    asl a
    tay

    lda objfctref,y
    sta objfctcall
    lda objfctref+2,y
    sta objfctcallh

    ; Null refresh callback: skip it (both examples register 0 here, and
    ; used to stay alive only by never calling objRefreshAll).
    and #$00ff
    ora objfctcall
    beq _oiral_nocall

    lda objcidx
    pha

    sep #$20
    jsl jslcallfct
    rep #$20
    pla
_oiral_nocall:

    ; --- WORKSPACE PATTERN: copy back after refresh callback ---
    lda objcidx
    asl a
    asl a
    asl a
    asl a
    asl a
    asl a
    tax
    SYNC_FROM_WORKSPACE

_oiral31:
    pla
    brl _oiral10

_oiral2:
    plx
    inx
    inx
    cpx #OB_TYPE_MAX*2
    beq _oiraend
    brl _oiral1

_oiraend:
    ply
    plx
    plb
    plp
    rtl

.ENDS

;==============================================================================
; CODE SECTION 1 - objCollidMap
;==============================================================================

.SECTION ".objects1_text" SUPERFREE

.accu 16
.index 16
.16bit

;------------------------------------------------------------------------------
; void objCollidMap(u16 objindex)  (index, or a handle: id byte masked)
;
; Workspace sync: copies workspace → buffer before, buffer → workspace after.
;------------------------------------------------------------------------------
objCollidMap:
    php
    phb

    phx
    phy

    sep #$20
    lda #$7e
    pha
    plb

    rep #$20
    lda 10,s                                ; get index (5+1+2+2)
    and #$00FF                              ; a handle works too: drop its id byte
    cmp #OB_MAX                             ; 80 slots: a larger index addressed past the pool (until 2026-10-05)
    bcc _oicmIn
    jmp _oicmOut
_oicmIn:

    ; --- Sync workspace → objbuffers before collision ---
    asl a
    asl a
    asl a
    asl a
    asl a
    asl a
    tax
    OBJ_ENTER

    stx objtmp2                             ; the offset every later `ldx objtmp2` indexes with

    lda objbuffers.1.yvel,x
    bpl _oicm1
    jmp _oicmtstyn
_oicm1:
    xba
    and #$00FF
    clc
    adc objbuffers.1.ypos+1,x
    clc
    adc objbuffers.1.yofs,x
    clc
    adc objbuffers.1.height,x
    bpl +
    lda #0000

+   lsr a
    lsr a
    and #$FFFE
    tay

    lda objbuffers.1.xpos+1,x
    clc
    adc objbuffers.1.xofs,x
    pha

    and #$0007
    clc
    adc objbuffers.1.width,x
    dec a
    lsr a
    lsr a
    lsr a
    inc a
    sta objtmp1

    pla
    lsr a
    lsr a
    and #$FFFE
    clc
    adc.w mapadrrowlut, y
    tay

    clc
    adc maptile_L1d
    tax
    phb
    sep #$20
    lda.l maptile_L1b        ; the map's bank (mapLoad stored it); was #$00 hardcoded
    pha
    plb
    rep #$20
    lda 0,x
    plb
    and #$03FF
    asl a
    tax
    lda metatilesprop, x
    sta objtmp3
    bra _oicm21

_oicm2:
    tya
    clc
    adc maptile_L1d
    tax
    phb
    sep #$20
    lda.l maptile_L1b        ; the map's bank (mapLoad stored it); was #$00 hardcoded
    pha
    plb
    rep #$20
    lda 0,x
    plb
    and #$03FF
    asl a
    tax
    lda metatilesprop, x
    sta objtmp3

_oicm21:
    ldx objtmp2
    sta objbuffers.1.tilesprop,x
    lda objbuffers.1.tilesprop,x
    cmp #T_LADDER
    beq _oicm3
    cmp #T_PLATE
    beq _oicm3

    cmp #T_FIRES
    bne _oicm22
    lda #ACT_BURN
    sta objbuffers.1.action,x   ; ,x added 2026-09-18: X holds the object
                                ; index here (ldx objtmp2 above, and the
                                ; neighbouring tilesprop stores use it) — the
                                ; unindexed form set slot 0's action instead
                                ; of the colliding object's. No map in the
                                ; corpus carries T_FIRES or T_SPIKE, so this
                                ; path was never exercised.
    brl _oicmtstx

_oicm22:
    cmp #T_SPIKE
    bne _oicm23
    lda #ACT_DIE
    sta objbuffers.1.action,x   ; ,x added 2026-09-18: X holds the object
                                ; index here (ldx objtmp2 above, and the
                                ; neighbouring tilesprop stores use it) — the
                                ; unindexed form set slot 0's action instead
                                ; of the colliding object's. No map in the
                                ; corpus carries T_FIRES or T_SPIKE, so this
                                ; path was never exercised.
    brl _oicmtstx

_oicm23:
    and #$ff00
    beq _oicm4

_oicm3:
    lda objtmp3
    sta objbuffers.1.tilestand,x

    lda objbuffers.1.yvel+1,x
    and #$00ff
    clc
    adc objbuffers.1.ypos+1,x
    clc
    adc objbuffers.1.yofs,x
    clc
    adc objbuffers.1.height,x
    inc a

    and #$fff8
    sec
    sbc objbuffers.1.yofs,x
    sec
    sbc objbuffers.1.height,x
    sta objbuffers.1.ypos+1,x
    stz objbuffers.1.yvel,x
    jmp _oicmtstx

_oicm4:
    rep #$20
    iny
    iny
    dec objtmp1
    beq _oicm5
    brl _oicm2

_oicm5:
    ldx objtmp2
    stz objbuffers.1.tilestand,x

    lda objbuffers.1.tilesprop,x
    beq _oicm61
    lda objbuffers.1.action,x
    and #ACT_CLIMB
    beq _oicm61
    brl _oicmtstx

_oicm61:
    lda objbuffers.1.yvel,x
    clc
    adc objgravity                          ; was `adc #GRAVITY`: the variable
                                            ; objInitEngine/objInitGravity write
                                            ; was never read, so the gravity
                                            ; argument did nothing (2026-09-18).
                                            ; objInitEngine seeds it with
                                            ; GRAVITY, so the default is unchanged.
    cmp #MAX_Y_VELOCITY+1
    bmi _oicm6
    lda #MAX_Y_VELOCITY

_oicm6:
    sta objbuffers.1.yvel,x
    brl _oicmtstx

_oicmtstyn:
    stz objbuffers.1.tilestand,x

    xba
    ora #$FF00
    clc
    adc objbuffers.1.ypos+1,x
    clc
    adc objbuffers.1.yofs,x
    bpl +

    lda #0000
+   lsr a
    lsr a
    and #$FFFE
    tay

    lda objbuffers.1.xpos+1,x
    clc
    adc objbuffers.1.xofs,x
    pha

    and #$0007
    clc
    adc objbuffers.1.width,x
    dec a
    lsr a
    lsr a
    lsr a
    inc a
    sta objtmp1

    pla
    lsr a
    lsr a
    and #$FFFE
    clc
    adc.w mapadrrowlut, y
    tay

    clc
    adc maptile_L1d
    tax
    phb
    sep #$20
    lda.l maptile_L1b        ; the map's bank (mapLoad stored it); was #$00 hardcoded
    pha
    plb
    rep #$20
    lda 0,x
    plb
    and #$03FF
    asl a
    tax
    lda metatilesprop, x
    bra _oicmtstyn2

_oicmtstyn1:
    tya
    clc
    adc maptile_L1d
    tax
    phb
    sep #$20
    lda.l maptile_L1b        ; the map's bank (mapLoad stored it); was #$00 hardcoded
    pha
    plb
    rep #$20
    lda 0,x
    plb
    and #$03FF
    asl a
    tax
    lda metatilesprop, x

_oicmtstyn2:
    ldx objtmp2
    sta objbuffers.1.tilesprop,x
    lda objbuffers.1.tilesprop,x
    cmp #T_LADDER
    beq _oicmtstyn4

    and #$ff00
    beq _oicmtstyn3

    lda objbuffers.1.yvel+1,x
    ora #$ff00
    clc
    adc objbuffers.1.ypos+1,x
    clc
    adc objbuffers.1.yofs,x
    clc
    adc #8
    and #$fff8
    sec
    sbc objbuffers.1.yofs,x
    sta objbuffers.1.ypos+1,x
    stz objbuffers.1.yvel,x
    brl _oicmtstyn4

_oicmtstyn3:
    iny
    iny
    dec objtmp1
    bne _oicmtstyn1

_oicmtstyn4:
    ldx objtmp2
    lda objbuffers.1.yvel,x
    clc
    adc objgravity                          ; was `adc #GRAVITY`: the variable
                                            ; objInitEngine/objInitGravity write
                                            ; was never read, so the gravity
                                            ; argument did nothing (2026-09-18).
                                            ; objInitEngine seeds it with
                                            ; GRAVITY, so the default is unchanged.
    cmp #MAX_Y_VELOCITY+1
    bmi _oicmtstyn5
    lda #MAX_Y_VELOCITY

_oicmtstyn5:
    sta objbuffers.1.yvel,x

_oicmtstx:
    ldx objtmp2
    lda objbuffers.1.xvel,x
    bne _oicmtstx1
    jmp _oicmend
_oicmtstx1:
    bpl _oicmtstx11
    jmp _oicmtstxn
_oicmtstx11:
    sec
    sbc objfriction
    bpl _oicmtstx12
    stz objbuffers.1.xvel,x
    jmp _oicmend

_oicmtstx12:
    sta objbuffers.1.xvel,x
    lda objbuffers.1.ypos+1,x
    clc
    adc objbuffers.1.yofs,x
    bpl +
    lda #0000

+   pha
    and #$0007
    clc
    adc objbuffers.1.height,x
    dec a
    lsr a
    lsr a
    lsr a
    inc a
    sta objtmp1

    pla
    lsr a
    lsr a
    and #$fffe
    tay

    lda objbuffers.1.xvel+1,x
    and #$00ff
    clc
    adc objbuffers.1.xpos+1,x
    clc
    adc objbuffers.1.xofs,x
    clc
    adc objbuffers.1.width,x
    lsr a
    lsr a
    and #$fffe
    clc
    adc.w mapadrrowlut, y

_oicmtstx13:
    tay
    clc
    adc maptile_L1d
    tax
    phb
    sep #$20
    lda.l maptile_L1b        ; the map's bank (mapLoad stored it); was #$00 hardcoded
    pha
    plb
    rep #$20
    lda 0,x
    plb
    and #$03FF
    asl a
    tax
    lda metatilesprop, x

    ldx objtmp2
    sta objbuffers.1.tilebprop,x
    lda objbuffers.1.tilebprop,x
    beq _oicmtstx14
    and #$ff00
    beq _oicmtstx14

    lda objbuffers.1.xvel+1,x
    and #$00ff
    clc
    adc objbuffers.1.xpos+ 1,x
    clc
    adc objbuffers.1.xofs,x
    clc
    adc objbuffers.1.width,x
    inc a
    and #$fff8
    sec
    sbc objbuffers.1.xofs,x
    sec
    sbc objbuffers.1.width,x
    sta objbuffers.1.xpos+ 1,x
    stz objbuffers.1.xvel,x
    brl _oicmend

_oicmtstx14:
    tya
    clc
    adc.l maprowsize
    dec objtmp1
    bne _oicmtstx13
    brl _oicmend

_oicmtstxn:
    clc
    adc objfriction
    bmi _oicmtstxna
    stz objbuffers.1.xvel,x
    brl _oicmend

_oicmtstxna:
    sta objbuffers.1.xvel,x
    lda objbuffers.1.ypos+1,x
    clc
    adc objbuffers.1.yofs,x
    bpl +
    lda #0000

+   pha
    and #$0007
    clc
    adc objbuffers.1.height,x
    dec a
    lsr a
    lsr a
    lsr a
    inc a
    sta objtmp1

    pla
    lsr a
    lsr a
    and #$fffe
    tay

    lda objbuffers.1.xvel+1,x
    ora #$ff00
    clc
    adc objbuffers.1.xpos+1,x
    clc
    adc objbuffers.1.xofs,x

    bpl _oicmtstxnb
    jmp _oicmend

_oicmtstxnb:
    lsr a
    lsr a
    and #$fffe
    clc
    adc.w mapadrrowlut, y

_oicmtstxnc:
    tay
    clc
    adc maptile_L1d
    tax
    phb
    sep #$20
    lda.l maptile_L1b        ; the map's bank (mapLoad stored it); was #$00 hardcoded
    pha
    plb
    rep #$20
    lda 0,x
    plb
    and #$03FF
    asl a
    tax
    lda metatilesprop, x

    ldx objtmp2
    sta objbuffers.1.tilebprop,x
    lda objbuffers.1.tilebprop,x
    beq _oicmtstxnd

    and #$ff00
    beq _oicmtstxnd

    lda objbuffers.1.xvel+1,x
    ora #$ff00
    clc
    adc objbuffers.1.xpos+ 1,x
    clc
    adc objbuffers.1.xofs,x
    clc
    adc #8
    and #$fff8
    sec
    sbc objbuffers.1.xofs,x
    sta objbuffers.1.xpos+ 1,x
    stz objbuffers.1.xvel,x

    brl _oicmend

_oicmtstxnd:
    tya
    clc
    adc.l maprowsize
    dec objtmp1
    bne _oicmtstxnc

_oicmend:
    ; --- Sync objbuffers → workspace after collision ---
    ldx objtmp2
    OBJ_LEAVE

_oicmOut:
    ply
    plx
    plb
    plp
    rtl

.ENDS

;==============================================================================
; CODE SECTION 2 - objCollidMap1D (no gravity)
;==============================================================================

.SECTION ".objects2_text" SUPERFREE

.accu 16
.index 16
.16bit

;------------------------------------------------------------------------------
; void objCollidMap1D(u16 objindex)  (index, or a handle: id byte masked)
;------------------------------------------------------------------------------
objCollidMap1D:
    php
    phb

    phx
    phy

    sep #$20
    lda #$7e
    pha
    plb

    rep #$20
    lda 10,s                                ; get index (5+1+2+2)
    and #$00FF                              ; a handle works too: drop its id byte
    cmp #OB_MAX                             ; 80 slots: a larger index addressed past the pool (until 2026-10-05)
    bcc _oicm1dIn
    jmp _oicm1dOut
_oicm1dIn:

    ; --- Sync workspace → objbuffers ---
    asl a
    asl a
    asl a
    asl a
    asl a
    asl a
    tax
    OBJ_ENTER

    stx objtmp2                             ; the offset every later `ldx objtmp2` indexes with

    lda objbuffers.1.yvel,x
    bpl _oicm1d1
    jmp _oicm1dtstyn
_oicm1d1:
    xba
    and #$00FF
    clc
    adc objbuffers.1.ypos+1,x
    clc
    adc objbuffers.1.yofs,x
    clc
    adc objbuffers.1.height,x
    bpl +
    lda #0000

+   lsr a
    lsr a
    and #$FFFE
    tay

    lda objbuffers.1.xpos+1,x
    clc
    adc objbuffers.1.xofs,x
    pha

    and #$0007
    clc
    adc objbuffers.1.width,x
    dec a
    lsr a
    lsr a
    lsr a
    inc a
    sta objtmp1

    pla
    lsr a
    lsr a
    and #$FFFE
    clc
    adc.w mapadrrowlut, y
    tay

    clc
    adc maptile_L1d
    tax
    phb
    sep #$20
    lda.l maptile_L1b        ; the map's bank (mapLoad stored it); was #$00 hardcoded
    pha
    plb
    rep #$20
    lda 0,x
    plb
    and #$03FF
    asl a
    tax
    lda metatilesprop, x
    sta objtmp3
    bra _oicm1d21

_oicm1d2:
    tya
    clc
    adc maptile_L1d
    tax
    phb
    sep #$20
    lda.l maptile_L1b        ; the map's bank (mapLoad stored it); was #$00 hardcoded
    pha
    plb
    rep #$20
    lda 0,x
    plb
    and #$03FF
    asl a
    tax
    lda metatilesprop, x
    sta objtmp3

_oicm1d21:
    ldx objtmp2
    sta objbuffers.1.tilesprop,x
    lda objbuffers.1.tilesprop,x
    cmp #T_LADDER
    beq _oicm1d3
    cmp #T_PLATE
    beq _oicm1d3

    cmp #T_FIRES
    bne _oicm1d22
    lda #ACT_BURN
    sta objbuffers.1.action,x   ; ,x added 2026-09-18: X holds the object
                                ; index here (ldx objtmp2 above, and the
                                ; neighbouring tilesprop stores use it) — the
                                ; unindexed form set slot 0's action instead
                                ; of the colliding object's. No map in the
                                ; corpus carries T_FIRES or T_SPIKE, so this
                                ; path was never exercised.
    brl _oicm1dtstx

_oicm1d22:
    cmp #T_SPIKE
    bne _oicm1d23
    lda #ACT_DIE
    sta objbuffers.1.action,x   ; ,x added 2026-09-18: X holds the object
                                ; index here (ldx objtmp2 above, and the
                                ; neighbouring tilesprop stores use it) — the
                                ; unindexed form set slot 0's action instead
                                ; of the colliding object's. No map in the
                                ; corpus carries T_FIRES or T_SPIKE, so this
                                ; path was never exercised.
    brl _oicm1dtstx

_oicm1d23:
    and #$ff00
    beq _oicm1d4

_oicm1d3:
    lda objtmp3
    sta objbuffers.1.tilestand,x

    lda objbuffers.1.yvel+1,x
    and #$00ff
    clc
    adc objbuffers.1.ypos+1,x
    clc
    adc objbuffers.1.yofs,x
    clc
    adc objbuffers.1.height,x
    inc a

    and #$fff8
    sec
    sbc objbuffers.1.yofs,x
    sec
    sbc objbuffers.1.height,x
    sta objbuffers.1.ypos+1,x
    stz objbuffers.1.yvel,x
    jmp _oicm1dtstx

_oicm1d4:
    rep #$20
    iny
    iny
    dec objtmp1
    beq _oicm1d5
    brl _oicm1d2

_oicm1d5:
    ldx objtmp2
    stz objbuffers.1.tilestand,x

    lda objbuffers.1.tilesprop,x
    beq _oicm1d61
    lda objbuffers.1.action,x
    and #ACT_CLIMB
    beq _oicm1d61
    brl _oicm1dtstx

_oicm1d61:
    brl _oicm1dtstx

_oicm1dtstyn:
    stz objbuffers.1.tilestand,x
    xba
    ora #$FF00
    clc
    adc objbuffers.1.ypos+1,x
    clc
    adc objbuffers.1.yofs,x
    bpl +
    lda #0000

+   lsr a
    lsr a
    and #$FFFE
    tay

    lda objbuffers.1.xpos+1,x
    clc
    adc objbuffers.1.xofs,x
    pha

    and #$0007
    clc
    adc objbuffers.1.width,x
    dec a
    lsr a
    lsr a
    lsr a
    inc a
    sta objtmp1

    pla
    lsr a
    lsr a
    and #$FFFE
    clc
    adc.w mapadrrowlut, y
    tay

    clc
    adc maptile_L1d
    tax
    phb
    sep #$20
    lda.l maptile_L1b        ; the map's bank (mapLoad stored it); was #$00 hardcoded
    pha
    plb
    rep #$20
    lda 0,x
    plb
    and #$03FF
    asl a
    tax
    lda metatilesprop, x
    bra _oicm1dtstyn2

_oicm1dtstyn1:
    tya
    clc
    adc maptile_L1d
    tax
    phb
    sep #$20
    lda.l maptile_L1b        ; the map's bank (mapLoad stored it); was #$00 hardcoded
    pha
    plb
    rep #$20
    lda 0,x
    plb
    and #$03FF
    asl a
    tax
    lda metatilesprop, x

_oicm1dtstyn2:
    ldx objtmp2
    sta objbuffers.1.tilesprop,x
    lda objbuffers.1.tilesprop,x
    cmp #T_LADDER
    beq _oicm1dtstx

    and #$ff00
    beq _oicm1dtstyn3

    lda objbuffers.1.yvel+1,x
    ora #$ff00
    clc
    adc objbuffers.1.ypos+1,x
    clc
    adc objbuffers.1.yofs,x
    clc
    adc #8
    and #$fff8
    sec
    sbc objbuffers.1.yofs,x
    sta objbuffers.1.ypos+1,x
    stz objbuffers.1.yvel,x
    brl _oicm1dtstx

_oicm1dtstyn3:
    iny
    iny
    dec objtmp1
    bne _oicm1dtstyn1


_oicm1dtstx:
    ldx objtmp2
    lda objbuffers.1.xvel,x
    bne _oicm1dtstx1
    jmp _oicm1dend
_oicm1dtstx1:
    bpl _oicm1dtstx11
    jmp _oicm1dtstxn

_oicm1dtstx11:
    lda objbuffers.1.ypos+1,x
    clc
    adc objbuffers.1.yofs,x
    bpl +
    lda #0000

+   pha
    and #$0007
    clc
    adc objbuffers.1.height,x
    dec a
    lsr a
    lsr a
    lsr a
    inc a
    sta objtmp1

    pla
    lsr a
    lsr a
    and #$fffe
    tay

    lda objbuffers.1.xvel+1,x
    and #$00ff
    clc
    adc objbuffers.1.xpos+1,x
    clc
    adc objbuffers.1.xofs,x
    clc
    adc objbuffers.1.width,x
    lsr a
    lsr a
    and #$fffe
    clc
    adc.w mapadrrowlut, y

_oicm1dtstx13:
    tay
    clc
    adc maptile_L1d
    tax
    phb
    sep #$20
    lda.l maptile_L1b        ; the map's bank (mapLoad stored it); was #$00 hardcoded
    pha
    plb
    rep #$20
    lda 0,x
    plb
    and #$03FF
    asl a
    tax
    lda metatilesprop, x

    ldx objtmp2
    sta objbuffers.1.tilebprop,x
    lda objbuffers.1.tilebprop,x
    beq _oicm1dtstx14
    and #$ff00
    beq _oicm1dtstx14

    lda objbuffers.1.xvel+1,x
    and #$00ff
    clc
    adc objbuffers.1.xpos+ 1,x
    clc
    adc objbuffers.1.xofs,x
    clc
    adc objbuffers.1.width,x
    inc a
    and #$fff8
    sec
    sbc objbuffers.1.xofs,x
    sec
    sbc objbuffers.1.width,x
    sta objbuffers.1.xpos+ 1,x
    stz objbuffers.1.xvel,x
    brl _oicm1dend

_oicm1dtstx14:
    tya
    clc
    adc.l maprowsize
    dec objtmp1
    bne _oicm1dtstx13
    brl _oicm1dend

_oicm1dtstxn:
    lda objbuffers.1.ypos+1,x
    clc
    adc objbuffers.1.yofs,x
    bpl +
    lda #0000

+   pha

    and #$0007
    clc
    adc objbuffers.1.height,x
    dec a
    lsr a
    lsr a
    lsr a
    inc a
    sta objtmp1

    pla
    lsr a
    lsr a
    and #$fffe
    tay

    lda objbuffers.1.xvel+1,x
    ora #$ff00
    clc
    adc objbuffers.1.xpos+1,x
    clc
    adc objbuffers.1.xofs,x

    bpl _oicm1dtstxnb
    jmp _oicm1dend

_oicm1dtstxnb:
    lsr a
    lsr a
    and #$fffe
    clc
    adc.w mapadrrowlut, y

_oicm1dtstxnc:
    tay
    clc
    adc maptile_L1d
    tax
    phb
    sep #$20
    lda.l maptile_L1b        ; the map's bank (mapLoad stored it); was #$00 hardcoded
    pha
    plb
    rep #$20
    lda 0,x
    plb
    and #$03FF
    asl a
    tax
    lda metatilesprop, x

    ldx objtmp2
    sta objbuffers.1.tilebprop,x
    lda objbuffers.1.tilebprop,x
    beq _oicm1dtstxnd

    and #$ff00
    beq _oicm1dtstxnd

    lda objbuffers.1.xvel+1,x
    ora #$ff00
    clc
    adc objbuffers.1.xpos+ 1,x
    clc
    adc objbuffers.1.xofs,x
    clc
    adc #8
    and #$fff8
    sec
    sbc objbuffers.1.xofs,x
    sta objbuffers.1.xpos+ 1,x
    stz objbuffers.1.xvel,x

    brl _oicm1dend

_oicm1dtstxnd:
    tya
    clc
    adc.l maprowsize
    dec objtmp1
    bne _oicm1dtstxnc

_oicm1dend:
    ; --- Opt-in friction (objInitFriction1D), both axes, toward zero ---
    rep #$20
    .ACCU 16
    lda objfriction1d
    beq _oicm1dfrdone
    ldx objtmp2
    lda objbuffers.1.xvel,x
    beq _oicm1dfry
    bmi _oicm1dfrxn
    sec
    sbc objfriction1d
    bpl _oicm1dfrxs
    lda #0
    bra _oicm1dfrxs
_oicm1dfrxn:
    clc
    adc objfriction1d
    bmi _oicm1dfrxs
    lda #0
_oicm1dfrxs:
    sta objbuffers.1.xvel,x
_oicm1dfry:
    lda objbuffers.1.yvel,x
    beq _oicm1dfrdone
    bmi _oicm1dfryn
    sec
    sbc objfriction1d
    bpl _oicm1dfrys
    lda #0
    bra _oicm1dfrys
_oicm1dfryn:
    clc
    adc objfriction1d
    bmi _oicm1dfrys
    lda #0
_oicm1dfrys:
    sta objbuffers.1.yvel,x
_oicm1dfrdone:

    ; --- Sync objbuffers → workspace after collision ---
    ldx objtmp2
    OBJ_LEAVE

_oicm1dOut:
    ply
    plx
    plb
    plp
    rtl

.ENDS

;==============================================================================
; CODE SECTION 3 - objLoadObjects
;==============================================================================

.SECTION ".objects3_text" SUPERFREE

.accu 16
.index 16
.16bit

;------------------------------------------------------------------------------
; void objLoadObjects(u8 *sourceO)
;------------------------------------------------------------------------------
objLoadObjects:
    php
    phb

    phx
    phy

    sep #$20
    lda #$0
    pha
    plb

    ; The table is copied whole, (OB_MAX*5+1)*2 bytes whatever its length,
    ; into objtmpbuf (bank $7E). The console cannot DMA from WRAM into the
    ; WRAM data port ($2180): with a source in WRAM nothing is written and
    ; the loop below would read the previous table, or zeros. So a table in
    ; WRAM is copied by the CPU with MVN: banks $7E and $7F each have
    ; theirs, and the low mirror (bank $00-$3F / $80-$BF, address below
    ; $2000: plain C RAM) is read through $7E, the same bytes, so that the
    ; fixed-size read past a short table stays in WRAM instead of reaching
    ; the I/O registers at $2100+. Any other source (ROM, SRAM) keeps the
    ; DMA. The pointer is a 4-byte slot since A6: address at 10,s, bank at
    ; 12,s.
    rep #$20
    .ACCU 16
    lda 10,s                                ; sourceO addr (param 1)
    cmp.w #$2000                            ; carry set: not in the low mirror
    sep #$20
    .ACCU 8
    lda 12,s                                ; sourceO bank (param 1, high word)
    bcs +
    bit #$40
    bne +                                   ; banks $40-$7F / $C0-$FF: no mirror
    lda #$7E                                ; the low mirror, read through $7E
+
    .ACCU 8
    cmp #$7E
    beq _oil_mvn7e
    cmp #$7F
    beq _oil_mvn7f

    sta.l $4304                             ; not WRAM: DMA to WMDATA
    rep #$20
    .ACCU 16
    lda 10,s                                ; sourceO addr (param 1)
    sta.l $4302
    lda #(OB_MAX*5)+1
    asl a
    sta.l $4305
    ldy #objtmpbuf.w
    sty $2181

    sep #$20
    .ACCU 8
    lda #$7e
    sta.l $2183
    ldx #$8000
    stx $4300

    lda #$01
    sta $420B
    bra _oil_copied

_oil_mvn7e:
    rep #$30
    .ACCU 16
    .INDEX 16
    lda 10,s                                ; sourceO addr (param 1)
    tax
    ldy #objtmpbuf.w
    lda #((OB_MAX*5)+1)*2-1                 ; MVN moves A + 1 bytes
    mvn $7E, $7E                            ; WLA-DX: mvn src_bank, dst_bank
    bra _oil_copied

_oil_mvn7f:
    rep #$30
    .ACCU 16
    .INDEX 16
    lda 10,s                                ; sourceO addr (param 1)
    tax
    ldy #objtmpbuf.w
    lda #((OB_MAX*5)+1)*2-1
    mvn $7F, $7E

_oil_copied:
    sep #$20
    .ACCU 8
    lda #$7e
    pha
    plb

    rep #$20
    ldx #$0000

_oilo1:
    lda objtmpbuf,x
    cmp #$ffff
    bne _oilo1_go                           ; inverted + brl: the sync macro and
    brl _oiloend                            ; the null guard grew this span
_oilo1_go:
    ; Push params in cproc L-to-R order (first param pushed first → farthest from SP)
    ; init(xp, yp, type, minx, maxx)
    pha                                     ; x (param 1, already in A from cmp)
    lda objtmpbuf+2,x                      ; y (param 2)
    pha
    lda objtmpbuf+4,x                      ; type (param 3)
    pha
    lda objtmpbuf+6,x                      ; minx (param 4)
    pha
    lda objtmpbuf+8,x                      ; maxx (param 5, last → closest to SP)
    pha
    lda objtmpbuf+4,x                      ; get type again
    asl a
    asl a
    tay
    inx
    inx
    inx
    inx
    inx
    inx
    inx
    inx
    inx
    inx
    stx objcidx
    lda objfctinit,y
    sta objfctcall
    lda objfctinit+2,y
    sta objfctcallh

    ; An object table naming a type with no init callback: skip the entry
    ; instead of jumping to $00:0000. obj_current_id is cleared so the sync below
    ; does not act on the previous entry's object.
    and #$00ff
    ora objfctcall
    bne _oilo_call
    lda #0
    sta.l obj_current_id
    bra _oilo_nocall
_oilo_call:

    jsl jslcallfct
_oilo_nocall:

    ; --- After init callback: sync workspace back for newly created object ---
    ; objNew already copied to workspace, init may have modified it.
    ; Need to copy workspace back to objbuffers for the new object.
    rep #$20
    lda.l obj_current_id
    beq _oilo_skip_sync                     ; if objNew returned 0, no object created
    and #$00ff                              ; extract index
    asl a
    asl a
    asl a
    asl a
    asl a
    asl a
    tax
    SYNC_FROM_WORKSPACE
_oilo_skip_sync:

    pla
    pla
    pla
    pla
    pla
    ldx objcidx
    brl _oilo1                              ; brl: span grew (see _oilo1)

_oiloend:
    ply
    plx
    plb
    plp
    rtl

.ENDS

;==============================================================================
; CODE SECTION 4 - objCollidObj
;==============================================================================

.SECTION ".objects4_text" SUPERFREE

.accu 16
.index 16
.16bit

;------------------------------------------------------------------------------
; u16 objCollidObj(u16 idx1, u16 idx2)  (indexes, or handles: id byte masked)
; Stack: 5-6 7-8
;------------------------------------------------------------------------------
objCollidObj:
    php
    phb

    phx
    phy

    sep #$20
    lda #$7e
    pha
    plb

    rep #$20
    stz.b tcc__r0                           ; direct page, like the compiler: an nmiSet() callback
                                            ; runs with D on its own register area (.w hit the main
                                            ; thread's through the $7E mirror until 2026-10-05)

    ; The workspace may hold an edit of one of the two objects (a callback
    ; that moved itself, then tests the contact): flush it first, as the map
    ; collision routines do. Without this the test read the slot's stale
    ; coordinates (fixed 2026-09-20; the libtest vector r_obj_cobj_no).
    SYNC_FROM_WORKSPACE

    ; cproc L-to-R: idx2 (p2) SP+10, idx1 (p1) SP+12 — slot indexes (a handle is masked down to one)
    lda 10,s                                ; idx2 (param 2, closest)
    and #$00FF                              ; a handle works too: drop its id byte
    cmp #OB_MAX                             ; 80 slots: a larger index addressed past the pool (until 2026-10-05)
    bcc _oicoIn2
    jmp _oicoend
_oicoIn2:
    asl a
    asl a
    asl a
    asl a
    asl a
    asl a
    tay
    lda objbuffers.1.xpos+1,y
    clc
    adc objbuffers.1.xofs,y
    bmi _oicoend
    sta objtmp1

    lda 12,s                                ; idx1 (param 1, farthest)
    and #$00FF                              ; a handle works too: drop its id byte
    cmp #OB_MAX                             ; 80 slots: a larger index addressed past the pool (until 2026-10-05)
    bcc _oicoIn1
    jmp _oicoend
_oicoIn1:
    asl a
    asl a
    asl a
    asl a
    asl a
    asl a
    tax
    lda objbuffers.1.xpos+1,x
    clc
    adc objbuffers.1.xofs,x
    bpl _oicor1
    lda #$0000
_oicor1:
    sta objtmp2

    cmp objtmp1
    bcs _oicor2
    adc objbuffers.1.width,x

    cmp objtmp1
    bmi _oicoend
    bra _oicor3

_oicor2:
    lda objtmp1
    clc
    adc objbuffers.1.width,y
    cmp objtmp2
    bmi _oicoend

_oicor3:
    lda objbuffers.1.ypos+1,y
    clc
    adc objbuffers.1.yofs,y
    sta objtmp3

    lda objbuffers.1.ypos+1,x
    clc
    adc objbuffers.1.yofs,x
    bpl _oicor4
    lda #$0000
_oicor4:
    sta objtmp4

    cmp objtmp3
    bcs _oicor5
    adc objbuffers.1.height,x
    cmp objtmp3
    bmi _oicoend

_oicor5:
    lda objtmp3
    clc
    adc objbuffers.1.height,y
    cmp objtmp4
    bmi _oicoend

    lda #$0001
    sta.b tcc__r0

_oicoend:
    ; The value is returned in A (cc65816), not in tcc__r0: every "no
    ; contact" exit used to return whatever A held — x + width, a y
    ; coordinate — and only the contact path returned 1 by accident
    ; (fixed 2026-09-20; libtest vector r_obj_cobj_no read 0x18).
    lda.b tcc__r0
    ply
    plx
    plb
    plp
    rtl

.ENDS

;==============================================================================
; CODE SECTION 5 - objUpdateXY
;==============================================================================

.SECTION ".objects5_text" SUPERFREE

.accu 16
.index 16
.16bit

;------------------------------------------------------------------------------
; void objUpdateXY(u16 objindex)  (index, or a handle: id byte masked)
;
; Workspace sync: copies workspace → buffer before, buffer → workspace after.
;------------------------------------------------------------------------------
objUpdateXY:
    php
    phb

    phx

    sep #$20
    lda #$7e
    pha
    plb

    rep #$20
    lda 8,s                                 ; get index (5+1+2)
    and #$00FF                              ; a handle works too: drop its id byte
    cmp #OB_MAX                             ; 80 slots: a larger index addressed past the pool (until 2026-10-05)
    bcc _oicuxyIn
    jmp _oicuxyOut
_oicuxyIn:

    ; --- Sync workspace → objbuffers ---
    asl a
    asl a
    asl a
    asl a
    asl a
    asl a
    tax
    OBJ_ENTER
    phx                                     ; the offset worked on, for OBJ_LEAVE

    clc
    lda objbuffers.1.xvel,x
    bpl _oicuxy2

    adc objbuffers.1.xpos,x
    sta objbuffers.1.xpos,x
    bcs _oicuxy1

    sep #$20
    dec objbuffers.1.xpos+2,x
    rep #$20
    brl _oicuxy1

_oicuxy2:
    adc objbuffers.1.xpos,x
    sta objbuffers.1.xpos,x
    bcc _oicuxy1
    sep #$20
    inc objbuffers.1.xpos+2,x
    rep #$20

_oicuxy1:
    clc
    lda objbuffers.1.yvel,x
    bpl _oicuxy3

    adc objbuffers.1.ypos,x
    sta objbuffers.1.ypos,x
    bcs _oicuxyend

    sep #$20
    dec objbuffers.1.ypos+2,x
    rep #$20
    brl _oicuxyend

_oicuxy3:
    adc objbuffers.1.ypos,x
    sta objbuffers.1.ypos,x
    bcc _oicuxyend
    sep #$20
    inc objbuffers.1.ypos+2,x
    rep #$20

_oicuxyend:
    ; --- Sync objbuffers → workspace ---
    plx
    OBJ_LEAVE

_oicuxyOut:
    plx
    plb
    plp
    rtl

.ENDS

;==============================================================================
; CODE SECTION 6 - objCollidMapWithSlopes
;==============================================================================

.SECTION ".objects6_text" SUPERFREE

.accu 16
.index 16
.16bit

_lutcol:
    .db $00,$01,$02,$03,$04,$05,$06,$07     ; 0020
    .db $07,$06,$05,$04,$03,$02,$01,$00     ; 0021
    .db $04,$04,$05,$05,$06,$06,$07,$07     ; 0022
    .db $07,$07,$06,$06,$05,$05,$04,$04     ; 0023
    .db $00,$00,$01,$01,$02,$02,$03,$03     ; 0024
    .db $03,$03,$02,$02,$01,$01,$00,$00     ; 0025
_lutcolInv:
    .db $07,$06,$05,$04,$03,$02,$01,$00     ; 0020
    .db $00,$01,$02,$03,$04,$05,$06,$07     ; 0021
    .db $07,$07,$06,$06,$05,$05,$04,$04     ; 0022
    .db $04,$04,$05,$05,$06,$06,$07,$07     ; 0023
    .db $03,$03,$02,$02,$01,$01,$00,$00     ; 0024
    .db $00,$00,$01,$01,$02,$02,$03,$03     ; 0025

;note: objtmp1 = tileCount
;note: objtmp2 = object byte offset
;note: objtmp3 = tileprop
;note: objtmp4 = enable slope flag
;note: tcc__r0 $00 = centerX
;note: tcc__r1 $02 = tile difference
;note: tcc__r2 $04 = centerX relative to tile
;note: tcc__r3 $06 = bottom spot
;note: tcc__r4 $08 = tileFlipState
;note: tcc__r5 $0A = slope correction value

;------------------------------------------------------------------------------
; Macros for slope management
;------------------------------------------------------------------------------

.MACRO OE_SETVELOCYTY
    lda objbuffers.1.yvel,x
    clc
    adc objgravity                          ; was `adc #GRAVITY`: the variable
                                            ; objInitEngine/objInitGravity write
                                            ; was never read, so the gravity
                                            ; argument did nothing (2026-09-18).
                                            ; objInitEngine seeds it with
                                            ; GRAVITY, so the default is unchanged.
    cmp #MAX_Y_VELOCITY+1
    bmi \1
    lda #MAX_Y_VELOCITY
.ENDM

.MACRO OE_GETTILEPROP
    clc
    adc maptile_L1d
    tax
    phb
    sep #$20
    lda.l maptile_L1b        ; the map's bank (mapLoad stored it); was #$00 hardcoded
    pha
    plb
    rep #$20
    lda 0,x
    plb
    .if \1 == 1
        pha
        and #$C000
        sta $08
        pla
    .endif
    and #$03FF
    asl a
    tax
    lda metatilesprop, x
.ENDM

.MACRO OE_GETYOFFSETLUT
    bpl +
    lda #0000
+   lsr a
    lsr a
    and #$FFFE
.ENDM

.MACRO OE_SETCENTERXNEW
    OE_SETCENTERXOLD

    lda objbuffers.1.xvel,x
    bpl +
    lda objbuffers.1.xvel+1,x
    ora #$FF00
    bra ++
+   lda objbuffers.1.xvel+1,x
    and #$00ff
    bne ++
    inc a
++  clc
    adc $00
    sta $00
.ENDM

.MACRO OE_SETCENTERXOLD
    lda objbuffers.1.width,x
    lsr a
    clc
    adc objbuffers.1.xpos+1,x
    clc
    adc objbuffers.1.xofs,x
    sta $00
.ENDM

.MACRO OE_CPTETILENUM
    pha
    and #$0007
    clc
    adc \2
    dec a
    lsr a
    lsr a
    lsr a
    inc a
    .if \1 == 1
    sec
    sbc objtmp4
    bpl +
    lda #$0000
    +:
    .endif
    sta objtmp1
    pla
    lsr a
    lsr a
    and #$FFFE
.ENDM

.MACRO OE_SETYPOS
    lda objbuffers.1.yvel+1,x
    .if \1 == 1
        and #$00ff
    .else
        ora #$ff00
    .endif
    clc
    adc objbuffers.1.ypos+1,x
    clc
    adc objbuffers.1.yofs,x
    .if \1 == 1
    clc
    adc objbuffers.1.height,x
    inc a
    .else
        clc
        adc #8
    .endif
    and #$fff8
    sec
    sbc objbuffers.1.yofs,x
    .if \1 == 1
        sec
        sbc objbuffers.1.height,x
    .endif
    sta objbuffers.1.ypos+1,x
    stz objbuffers.1.yvel,x
.ENDM

.MACRO OE_ADDX
    lda objbuffers.1.xvel+1,x
    .if \1 == 1
        and #$00ff
    .else
        ora #$ff00
    .endif
    clc
    adc objbuffers.1.xpos+1,x
    clc
    adc objbuffers.1.xofs,x
    .if \1 == 1
    clc
    adc objbuffers.1.width,x
    .endif
.ENDM

.MACRO OE_SETXPOS
    OE_ADDX \1
    .if \1 == 1
    inc a
    .else
        clc
        adc #8
    .endif
    and #$fff8
    sec
    sbc objbuffers.1.xofs,x
    .if \1 == 1
        sec
        sbc objbuffers.1.width,x
    .endif
    sta objbuffers.1.xpos+1,x
    stz objbuffers.1.xvel,x
.ENDM

.MACRO OE_SETOBJHANDLE_STK
    lda \1,s
    and #$00FF                              ; index, or a handle's index byte
    xba
    lsr a
    lsr a
    tax
    sta objtmp2
.ENDM

;------------------------------------------------------------------------------
; void objCollidMapWithSlopes(u16 objindex)  (index, or a handle: id byte masked)
;------------------------------------------------------------------------------
objCollidMapWithSlopes:
    php
    phb
    phx
    phy
    sep #$20
    lda #$7e
    pha
    plb
    rep #$20
    stz $0A

    ; --- Sync workspace → objbuffers ---
    lda 10,s                                ; get index
    and #$00FF                              ; a handle works too: drop its id byte
    cmp #OB_MAX                             ; 80 slots: a larger index addressed past the pool (until 2026-10-05)
    bcc _oicmsIn
    jmp _oicmsOut
_oicmsIn:
    asl a
    asl a
    asl a
    asl a
    asl a
    asl a
    tax
    OBJ_ENTER

    stx objtmp2                             ; (was OE_SETOBJHANDLE_STK 10: the slot's offset again)
    stz objtmp4

_oicmsPrecheck:
    ldx objtmp2
    lda objbuffers.1.yvel,x
    bpl _oicmsCheckSlopes1
    jmp _oicmsCheckXvelNotZero

_oicmsCheckSlopes1:
    stz objtmp1
    OE_SETCENTERXOLD
    lda objbuffers.1.ypos+1,x
    clc
    adc objbuffers.1.yofs,x
    clc
    adc objbuffers.1.height,x
    sta $06
    dec a

    OE_GETYOFFSETLUT
    sta $02
    tay

_oicmsCheckSlopes11:
    lda $00
    lsr a
    lsr a
    and #$FFFE
    clc
    adc.w mapadrrowlut, y
    tay
    OE_GETTILEPROP 0
    sta objtmp3

_oicmsCheckSlopes12:
    and #T_SLOPES
    beq ++

    ldx objtmp2
    lda objtmp1
    bne +
    lda objbuffers.1.yvel+1,x
    and #$00ff
    clc
    adc $06
    dec a
    OE_GETYOFFSETLUT
    tay
    cmp $02
    beq _oicmsEnableResolveSlope
    lda objbuffers.1.yvel+1,x
    and #$FF07
    stz objbuffers.1.yvel+1,x

+   bra _oicmsEnableResolveSlope

++  lda objtmp1
    bne _oicmsCheckXvelNotZero

    lda objbuffers.1.yvel+1,x
    and #$00ff
    clc
    adc $06
    dec a
    OE_GETYOFFSETLUT
    tay

    inc objtmp1
    brl _oicmsCheckSlopes11

_oicmsEnableResolveSlope:
    inc objtmp4

_oicmsCheckXvelNotZero:
    ldx objtmp2
    lda objbuffers.1.xvel,x
    bne +
    brl _oicmsCheckYvelDirection
+   bpl _oicmsXRightReduceFriction
    jmp _oicmsXLeftReduceFriction

_oicmsXRightReduceFriction:
    sec
    sbc objfriction
    bpl _oicmststx12
    stz objbuffers.1.xvel,x
    jmp _oicmsCheckYvelDirection

_oicmststx12:
    sta objbuffers.1.xvel,x
    lda objbuffers.1.ypos+1,x
    clc
    adc objbuffers.1.yofs,x
    bpl +
    lda #0000

+   OE_CPTETILENUM 1 objbuffers.1.height,x
    bne +
    jmp _oicmsCheckYvelDirection

+   tay
    OE_ADDX 1
    lsr a
    lsr a
    and #$fffe
    clc
    adc.w mapadrrowlut, y

_oicmsXResolveColRight:
    tay
    OE_GETTILEPROP 0

    ldx objtmp2
    sta objbuffers.1.tilebprop,x
    lda objbuffers.1.tilebprop,x
    beq _oicmsXSelectNextTile
    and #$ff00
    beq _oicmsXSelectNextTile

    OE_SETXPOS 1
    brl _oicmsCheckYvelDirection

_oicmsXSelectNextTile:
    tya
    clc
    adc.l maprowsize
    dec objtmp1
    bne _oicmsXResolveColRight
    brl _oicmsCheckYvelDirection

_oicmsXLeftReduceFriction:
    clc
    adc objfriction
    bmi _oicmststxna
    stz objbuffers.1.xvel,x
    brl _oicmsCheckYvelDirection

_oicmststxna:
    sta objbuffers.1.xvel,x
    lda objbuffers.1.ypos+1,x
    clc
    adc objbuffers.1.yofs,x
    bpl +
    lda #0000

+   OE_CPTETILENUM 1 objbuffers.1.height,x
    tay

    OE_ADDX 0
    bpl _oicmststxnb
    jmp _oicmsCheckYvelDirection

_oicmststxnb:
    lsr a
    lsr a
    and #$fffe
    clc
    adc.w mapadrrowlut, y

_oicmststxnc:
    tay
    OE_GETTILEPROP 0
    ldx objtmp2
    sta objbuffers.1.tilebprop,x
    lda objbuffers.1.tilebprop,x
    beq _oicmststxnd

    and #$ff00
    beq _oicmststxnd
    OE_SETXPOS 0

    brl _oicmsCheckYvelDirection

_oicmststxnd:
    tya
    clc
    adc.l maprowsize
    dec objtmp1
    bne _oicmststxnc
    brl _oicmsCheckYvelDirection

_oicmsResolveSlope1:
    lda objbuffers.1.yvel+1,x
    and #$00ff
    clc
    adc $06
    dec a
    sta objtmp4

    OE_GETYOFFSETLUT
    tay
    OE_SETCENTERXNEW
    lsr a
    lsr a
    and #$FFFE
    clc
    adc.w mapadrrowlut, y
    tay
    OE_GETTILEPROP 1
    sta objtmp3
    cmp #$0030
    bcs _oicmsPrepYvelDown
    cmp #$0020
    bcc _oicmsPrepYvelDown

_oicmsResolveSlope2:
    lda $00
    and #$0007
    sta $04

    lda objtmp3
    sec
    sbc #T_SLOPES
    asl a
    asl a
    asl a
    adc $04
    tax

    lda $08
    sep #$20
    xba
    and #$40
    beq +
    lda.l _lutcol,x
    bra ++
+   lda.l _lutcolInv,x
++  sta $0A

_oicmsResolveSlope3:
    ldx objtmp2
    lda objtmp4

    and #$07
    cmp $0A
    rep #$20
    bcs +
    brl _oicms61

 +  lda objtmp3
    sta objbuffers.1.tilestand,x

    lda objtmp4
    and #$fff8
    sec
    sbc objbuffers.1.yofs,x
    sec
    sbc objbuffers.1.height,x
    sep #$20
    clc
    adc $0A
    rep #$20
    inc a

    sta objbuffers.1.ypos+1,x
    stz objbuffers.1.yvel,x
    brl _oicmsend

_oicmsCheckYvelDirection:
    ldx objtmp2
    lda objtmp4
    beq +
    brl _oicmsResolveSlope1
 +  lda objbuffers.1.yvel,x
    bpl _oicms11
    jmp _oicmststyn

_oicmsPrepYvelDown:
    rep #$20
    ldx objtmp2
    stz objtmp4
    lda objbuffers.1.yvel,x

_oicms11:
    xba
    and #$00FF
    clc
    adc objbuffers.1.ypos+1,x
    clc
    adc objbuffers.1.yofs,x
    clc
    adc objbuffers.1.height,x
    bpl +
    lda #0000

+   lsr a
    lsr a
    and #$FFFE
    tay

    lda objbuffers.1.xpos+1,x
    clc
    adc objbuffers.1.xofs,x
    OE_CPTETILENUM 0 objbuffers.1.width,x
    clc
    adc.w mapadrrowlut, y

    tay
    OE_GETTILEPROP 0
    sta objtmp3
    bra _oicms21

_oicms2:
    tya
    OE_GETTILEPROP 0
    sta objtmp3

_oicms21:
    ldx objtmp2
    sta objbuffers.1.tilesprop,x
    lda objbuffers.1.tilesprop,x
    cmp #T_LADDER
    beq _oicms3
    cmp #T_PLATE
    beq _oicms3

    cmp #T_FIRES
    bne _oicms22
    lda #ACT_BURN
    sta objbuffers.1.action,x   ; ,x added 2026-09-18: X holds the object
                                ; index here (ldx objtmp2 above, and the
                                ; neighbouring tilesprop stores use it) — the
                                ; unindexed form set slot 0's action instead
                                ; of the colliding object's. No map in the
                                ; corpus carries T_FIRES or T_SPIKE, so this
                                ; path was never exercised.
    jmp _oicmsend

_oicms22:
    cmp #T_SPIKE
    bne _oicms23
    lda #ACT_DIE
    sta objbuffers.1.action,x   ; ,x added 2026-09-18: X holds the object
                                ; index here (ldx objtmp2 above, and the
                                ; neighbouring tilesprop stores use it) — the
                                ; unindexed form set slot 0's action instead
                                ; of the colliding object's. No map in the
                                ; corpus carries T_FIRES or T_SPIKE, so this
                                ; path was never exercised.
    jmp _oicmsend

_oicms23:
    and #$ff00
    beq _oicms4

_oicms3:
    lda objtmp3
    sta objbuffers.1.tilestand,x
    OE_SETYPOS 1
    jmp _oicmsend

_oicms4:
    rep #$20
    iny
    iny
    dec objtmp1
    beq _oicms5
    brl _oicms2

_oicms5:
    ldx objtmp2
    stz objbuffers.1.tilestand,x

    lda objbuffers.1.tilesprop,x
    beq _oicms61
    lda objbuffers.1.action,x
    and #ACT_CLIMB
    beq _oicms61
    brl _oicmsend

_oicms61:
    OE_SETVELOCYTY _oicms6

_oicms6:
    sta objbuffers.1.yvel,x
    brl _oicmsend

_oicmststyn:
    stz objbuffers.1.tilestand,x
    xba
    ora #$FF00
    clc
    adc objbuffers.1.ypos+1,x
    clc
    adc objbuffers.1.yofs,x
    bpl +

    lda #0000
+   lsr a
    lsr a
    and #$FFFE
    tay

    lda objbuffers.1.xpos+1,x
    clc
    adc objbuffers.1.xofs,x

    OE_CPTETILENUM 0 objbuffers.1.width

    clc
    adc.w mapadrrowlut, y
    tay

    OE_GETTILEPROP 0
    bra _oicmststyn2

_oicmststyn1:
    tya
    OE_GETTILEPROP 0

_oicmststyn2:
    ldx objtmp2
    sta objbuffers.1.tilesprop,x
    lda objbuffers.1.tilesprop,x
    cmp #T_LADDER
    beq _oicmststyn4

    and #$ff00
    beq _oicmststyn3

    OE_SETYPOS 0
    bra _oicmststyn4

_oicmststyn3:
    iny
    iny
    dec objtmp1
    bne _oicmststyn1

_oicmststyn4:
    ldx objtmp2
    OE_SETVELOCYTY _oicmststyn5
_oicmststyn5:
    sta objbuffers.1.yvel,x

_oicmsend:
    ; --- Sync objbuffers → workspace after collision ---
    ldx objtmp2
    OBJ_LEAVE

_oicmsOut:
    ply
    plx
    plb
    plp
    rtl

.ENDS

;==============================================================================
; Accessors for what used to be exported globals (decision D4, 2026-10-03)
;==============================================================================

.SECTION ".objects_access_text" SUPERFREE

;------------------------------------------------------------------------------
; u16 objGetCurrentId(void);
;------------------------------------------------------------------------------
; Handle of the last object objNew() created. Inside an init callback it is
; the object being created (objNew has not returned yet). Was the global
; objgetid.
;------------------------------------------------------------------------------
objGetCurrentId:
    php
    rep #$20
    .ACCU 16
    lda.l obj_current_id
    plp
    rtl

;------------------------------------------------------------------------------
; void objKillCurrent(void);
;------------------------------------------------------------------------------
; Inside an update callback: kill the object being updated, once the callback
; returns. Was "objtokill = 1".
;------------------------------------------------------------------------------
objKillCurrent:
    php
    sep #$20
    .ACCU 8
    lda #$01
    sta.l obj_kill_flag
    plp
    rtl

.ENDS
