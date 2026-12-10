;==============================================================================
; OpenSNES - apustream receiver: the SPC700 half of the apustream module
;==============================================================================
; The CPU streams data to APU RAM with three HDMA channels during the
; picture (lib/source/apustream.asm, snes/apustream.h). One scanline carries
; one "row": a pair of bytes on $F4/$F5, a single byte on $F6 and the row
; number on $F7. HDMA writes $2140..$2143 in channel order, so the number
; arrives last: when it is the one awaited, the data is already there.
;
;   numbers 0..62   data row n of the current entry
;   $80 | tag6      header of an entry (held 2 lines): $F4/$F5 = destination
;                   D in APU RAM, $F6 = 2m (m = the entry's rows)
;
; An entry of m rows carries 3m bytes: pair n goes to D+2n and D+2n+1,
; single n to D+2m+n. The CPU's data is therefore the plain bytes of
; D..D+3m-1: no permutation. The store operands are rewritten per entry.
;
; Acknowledge: $F4 = rows of the current entry received, $F7 = the code of
; the current entry. Ticks: $F5/$F6 = 16-bit count, read by the CPU for the
; per-entry guard.
;
; Rules (each found necessary by measurement, see the module's notes):
;   - a row is stored only if its number is the one awaited (y), and only
;     if the number is still on the port after the three loads (no tear);
;   - the header of the current entry re-arms y where the entry is;
;   - the header of the next entry (tag + 1) opens it only when the current
;     entry is complete; any other header disarms;
;   - after every tick, disarm: a header may have passed while the receiver
;     was deaf, and a row n of another entry must not be taken for ours.
;
; THE TICK. A sound driver that embeds this receiver does its own work at
; the point marked "DRIVER TICK" below, inside `tick`. Everything else in
; that block (the count, its publication on $F5/$F6, the disarm) stays. The
; stock receiver stands in for a driver with a busy loop of TICK_WORK
; iterations (10 SPC700 cycles each), given by the CPU at the handshake:
; 0 = no work. The timer is timer 0 at 8 kHz / 160 = 50 Hz.
;
; Handshake (apuStreamInit):
;   receiver: waits for CPUIO0 = 0, answers $A5 on port 0
;   CPU:      TICK_WORK on ports 1/2, then 1 on port 0 (starts the timer)
;   receiver: $5A on port 1;  CPU: 2 on port 0;  receiver: 0 on ports 1/2
;
; APU RAM used: code at $0200 (225 bytes), direct page $02-$0F; no call nor
; push, so no stack use beyond what the IPL left. With the SPC700's registers
; at $00F0-$00FF, destinations must stay at $0300 and above (the tool,
; opensnes-apustream, refuses lower ones).
;
; Every way out of hdr goes through tchk, the timer read: a header code can
; stay on $F7 for a whole vblank (a table's last line) or for good (a stream
; stopped on one), and the tick must not wait for it.
;==============================================================================

.include "memmap_spc700.inc"

.DEFINE TICK_WORK $02       ; 16-bit, from the handshake
.DEFINE CNT       $04
.DEFINE TICKS     $06
.DEFINE TM        $08       ; 2m of the entry being opened (TM+1 = 0)
.DEFINE M2        $0A       ; 2m of the current entry
.DEFINE TC        $0B       ; header code of the current entry
.DEFINE NC        $0C       ; header code of the next entry
.DEFINE OFF       $7F       ; y when disarmed: never a number on $F7
.DEFINE LOGP      $0E       ; APUSTREAM_LOG builds only: the log pointer
.DEFINE LOG       $7000

.BANK 0 SLOT 0
.ORG $0200
start:
    clrp
    mov x, #$EF
    mov sp, x
-   mov a, $F4
    bne -
    mov $F4, #$A5
-   mov a, $F4
    cmp a, #1
    bne -
    mov a, $F5
    mov TICK_WORK, a
    mov a, $F6
    mov TICK_WORK+1, a
    mov a, #0
    mov TICKS, a
    mov TICKS+1, a
    mov TM+1, a
    mov M2, a               ; the virtual entry 0 is empty: complete
    mov TC, #$80
    mov NC, #$81
.IFDEF APUSTREAM_LOG
    mov LOGP, #<LOG
    mov LOGP+1, #>LOG
.ENDIF
    mov $FA, #160           ; timer 0: 8 kHz / 160 = 50 Hz
    mov $F1, #$01
    mov a, $FD
    mov x, #0
    mov y, #0
    mov $F4, y
    mov $F7, #$80
    mov y, #OFF
    mov $F5, #$5A           ; ready
-   mov a, $F4
    cmp a, #2
    bne -
    mov $F5, #0             ; the tick count starts at 0
    mov $F6, #0
wait:
    cmp y, $F7              ; the number comes last: the data is there
    beq row
    mov a, $F7
    bmi hdr
tchk:                       ; every way out of hdr comes through here: a
    mov a, $FD              ; header code that stays on $F7 (the last line of
    bne tick                ; a frame, a stream stopped on one) must not
    jmp !wait               ; stop the tick
row:
    mov a, $F4
O1a: mov !$0000+x, a
    inc x
    mov a, $F5
O1b: mov !$0000+x, a
    inc x
    mov a, $F6
O3: mov !$0000+y, a
    cmp y, $F7              ; the row is still the one read: no tear
    bne torn
    inc y
    mov $F4, y              ; the ack
    jmp !wait
torn:
    dec x
    dec x
    jmp !wait
tick:
    incw TICKS
    mov $F5, TICKS
    mov $F6, TICKS+1
    ; ---- DRIVER TICK: a sound driver does its per-tick work here. It may
    ; use A, X, Y only if it restores X (the pair index); it must not write
    ; $F4 or $F7, nor touch the direct page above. The stock receiver
    ; spends TICK_WORK iterations instead.
    movw ya, TICK_WORK
    beq +
    movw CNT, ya
-   decw CNT
    bne -
+
    ; ---- end of DRIVER TICK
    mov y, #OFF             ; deaf: a header may have passed unseen; the
    jmp !wait               ; next header of this entry re-arms
hdr:                        ; a = code >= $80
    cbne TC, hnot
    mov a, x                ; header of the current entry: re-arm where we are
    lsr a
    mov y, a
    jmp !tchk
hnot:
    cbne NC, hoff
    cmp x, M2               ; the current entry is complete?
    bne hoff
    mov a, $F6
    mov TM, a
    mov a, $F4
    mov y, $F5
    cmp NC, $F7             ; no tear
    bne hoff
    mov !O1a+1, a
    mov !O1a+2, y
    mov !O1b+1, a
    mov !O1b+2, y
    addw ya, TM
    mov !O3+1, a
    mov !O3+2, y
    mov a, TM
    mov M2, a
    mov y, #0               ; the row before the code: a CPU that reads the
    mov $F4, y              ; code first never pairs the new code with an old row
    mov a, NC
    mov TC, a
    mov $F7, a
    inc a
    and a, #$3F
    or a, #$80
    mov NC, a
    mov x, #0
.IFDEF APUSTREAM_LOG
    mov a, TICKS            ; test builds only (devtools/apustreambench): the
    mov [LOGP]+y, a         ; tick of each entry opened, in order (16 cycles;
    incw LOGP               ; 40 made the receiver miss row 0)
.ENDIF
    jmp !tchk               ; measured: straight to wait instead loses 20 %
                            ; (the next pass meets the header still there and
                            ; spends the re-arm while row 0 goes by)
hoff:
    mov y, #OFF
    jmp !tchk
recv_end:
