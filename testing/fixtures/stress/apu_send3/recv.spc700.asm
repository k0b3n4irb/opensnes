;----------------------------------------------------------------------
; apu_send3 fixture: the SPC700 side of apuSend3() (main.c says the cases)
;
; Every case starts with a header of two exchanges, sent by apuSend3()
; itself:  [dst lo, dst hi, mode]  [count lo, count hi, param]
; then `count` exchanges of data. An exchange is taken when port 0 differs
; from the value it held at the previous one (lastk): consecutive indices
; differ for any mask of the form 2^n - 1, so this side needs neither the
; start index nor the mask, and logs the index of each exchange.
;
; modes (test receiver: stores the three bytes at dst, dst+3, ..., and the
; index of each exchange at dst + $0400, dst + $0401, ...):
;   0  echo every exchange
;   1  answer the last exchange with `param` instead of its index (a driver
;      whose "finished" byte overwrites the last echo)
;   2  answer the first exchange with `param`, then back to the header
;      (the done value must not be accepted before the last exchange)
;   3  echo `param` exchanges, then take the next one without answering
;      and go back to the header (a driver that stops answering)
;   5  eager: `count` exchanges from index `param` (mask $FF), port 3 read
;      FIRST, as soon as the index shows: the byte apuSend3() writes last
;      before the index; a sender that wrote the index before its data
;      would be caught here
;   4  bench: `count` BRR blocks of 9 bytes (3 exchanges each) to BENCH_BUF
;      by the fast loop below, first index `param`, mask $FF (the shape the
;      tutorial recommends)
;
; Start: waits for the CPU to park port 0 at $00 (apuExecute does), then
; shows $A5 on port 0: the CPU sends its first header after reading it.
;----------------------------------------------------------------------

.include "memmap_spc700.inc"

.DEFINE dst     $00     ; word: where the next data byte goes
.DEFINE lg      $02     ; word: where the next index goes
.DEFINE cnt     $04     ; word: exchanges left
.DEFINE mode    $06
.DEFINE param   $07
.DEFINE lastk   $08     ; port 0 as the CPU wrote it at the last exchange
.DEFINE bend    $09     ; bench: 9 x blocks, the end of Y
.DEFINE t0      $10     ; the three bytes of the exchange just taken
.DEFINE t1      $11
.DEFINE t2      $12

.DEFINE BENCH_BUF $E000

; One exchange of the bench loop: X = the index expected, Y = the offset of
; the block in BENCH_BUF. Port 0 is answered as soon as the last port is
; read, before the last store: the CPU may write the next exchange while
; this side finishes.
.MACRO RX3 ARGS OFS
_w\@:
    cmp x, $F4              ; 3  the index expected?
    bne _w\@                ; 2 (4 taken)
    mov a, $F5              ; 3
    mov !BENCH_BUF+OFS+y, a ; 6
    mov a, $F6              ; 3
    mov !BENCH_BUF+OFS+1+y, a ; 6
    mov a, $F7              ; 3
    mov $F4, x              ; 4  echo: the ports are free
    mov !BENCH_BUF+OFS+2+y, a ; 6
    inc x                   ; 2  next index (mask $FF)
.ENDM

.BANK 0 SLOT 0
.ORG $0200

start:
    clrp
    mov x, #$EF
    mov sp, x
-   mov a, $F4              ; apuExecute() parks port 0 at $00
    bne -
    mov lastk, #$00
    mov $F4, #$A5           ; ready

header:
    call !get_ex
    mov dst, t0
    mov dst+1, t1
    mov mode, t2
    mov $F4, lastk
    call !get_ex
    mov cnt, t0
    mov cnt+1, t1
    mov param, t2
    mov lg, dst
    mov a, dst+1
    clrc
    adc a, #$04
    mov lg+1, a
    mov $F4, lastk
    mov a, mode
    cmp a, #4
    bne +
    jmp !bench
+   cmp a, #5
    bne recv
    jmp !eager

recv:
    mov a, cnt
    or a, cnt+1
    beq header
    call !get_ex
    mov a, mode
    cmp a, #3
    bne +
    mov a, param
    beq header              ; mode 3, none left to answer: silence
    dec param
+   mov y, #0
    mov a, t0
    mov [dst]+y, a
    inc y
    mov a, t1
    mov [dst]+y, a
    inc y
    mov a, t2
    mov [dst]+y, a
    mov y, #0
    mov a, lastk
    mov [lg]+y, a
    clrc
    adc dst, #3
    adc dst+1, #0
    incw lg
    decw cnt
    mov a, mode
    cmp a, #2
    beq answer_param
    cmp a, #1
    bne echo
    mov a, cnt
    or a, cnt+1
    bne echo
answer_param:               ; modes 1 (last exchange) and 2 (first)
    mov $F4, param
    jmp !header
echo:
    mov $F4, lastk
    jmp !recv

; Wait for port 0 to change, take the three bytes (written before the index
; by the CPU, so stable now). Does not answer. Port 0 is read again once
; the change is seen: a port read that lands on the other side's write can
; return a wrong value (snesdev wiki, Errata, S-SMP; the CPU side reads the
; OR of the old and new values, MMIO registers, APUIOn), and such a value
; would be logged, and answered, as the index.
get_ex:
-   mov a, $F4
    cmp a, lastk
    beq -
    mov a, $F4
    mov lastk, a
    mov t0, $F5
    mov t1, $F6
    mov t2, $F7
    ret

bench:
    mov a, #9
    mov y, cnt
    mul ya
    mov bend, a             ; 9 x blocks (28 at most: Y is 8 bits)
    mov x, param
    mov y, #0
b_block:                    ; one BRR block = three exchanges
    RX3 0
    RX3 3
    RX3 6
    mov a, y                ; 2
    clrc                    ; 2
    adc a, #9               ; 2
    mov y, a                ; 2
    cmp y, bend             ; 3
    bne b_block             ; 4 taken
    dec x
    mov lastk, x
    jmp !header

eager:
    mov x, param
e_next:
    mov a, cnt
    or a, cnt+1
    beq e_end
-   cmp x, $F4
    bne -
    mov a, $F7              ; at once: port 3 first
    mov t2, a
    mov t1, $F6
    mov t0, $F5
    mov $F4, x
    mov y, #0
    mov a, t0
    mov [dst]+y, a
    inc y
    mov a, t1
    mov [dst]+y, a
    inc y
    mov a, t2
    mov [dst]+y, a
    clrc
    adc dst, #3
    adc dst+1, #0
    decw cnt
    inc x
    bra e_next
e_end:
    dec x
    mov lastk, x
    jmp !header
