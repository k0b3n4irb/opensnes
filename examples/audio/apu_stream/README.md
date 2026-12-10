# apu_stream — 16 KB to APU RAM by HDMA, during the picture

![Screenshot](apu_stream.png)

Sends a 16 000-byte file to APU RAM `$2000` with the `apustream` module:
three HDMA channels write a row of three bytes to the APU ports on every
line of the picture, and a small receiver on the SPC700 stores the rows it
is waiting for and acknowledges them. The CPU does not copy the bytes: it
spends about three lines of the vblank rereading the acknowledge and
repointing the channels, then rebuilds the next table during the frame.
The screen counts the bytes acknowledged, then says how many frames it
took (41 in NTSC on luna; the figure depends on where the receiver's 50 Hz
tick falls against the picture, see below).

ROM mode: LoROM (project default).

## SNES Concepts

- HDMA indirect mode aimed at the APU ports `$2140-$2143`: a pair channel
  (mode 1, `$2140-41`), a single channel (`$2142`) and the row number
  (`$2143`), one row a line
- A receiver that acknowledges what it stored, so that a frame where the
  CPU is late replays rows the receiver ignores instead of losing any
- A per-frame engine in two parts: the vblank part (must end inside the
  vblank) and the active part (builds the next table during the picture)
- A file converted at build time by its settings file:
  `res/payload.bin.toml` names `opensnes-apustream`, which cuts the file
  into entries of up to 189 bytes, each with its header record, and writes
  `res/payload.inc` (`payload_entries[]`, `payload_ENTRIES`)

## The loop

```c
apuStreamLoadReceiver();          /* the stock receiver, to APU RAM $0200 */
apuStreamInit(&cfg);              /* channels 1, 2, 3 */
while (1) {
    WaitForVBlank();
    apuStreamVblank();            /* first thing after the vblank starts */
    apuStreamUpdate();
    refill();                     /* apuStreamPush() while apuStreamFree() */
}
```

The destination must stay at `$0300` or above: below it are the receiver's
direct page, the SPC700's own registers at `$00F0-$00FF` (a byte stored
there would set a timer, the DSP address or a port), the stack page and the
receiver's code at `$0200`. `opensnes-apustream` refuses a lower `aram`.
`apuStreamInit()` and `apuStreamStop()` are main-thread calls.

## How fast

The receiver of a real sound driver also does its own work on a timer
tick (50 Hz here, `tickWork` iterations of a busy loop in the stock
receiver; 0 in this example). While it ticks it hears nothing, and the
rest of the entry in flight waits for the next frame. So the bytes a frame
depend on where the tick falls against the picture: on luna, 365 to 590
bytes a frame without tick work, less with it (`devtools/apustreambench`
measures the grid). This example takes 41 frames in NTSC and 115 in PAL,
where its tick falls inside the picture.

## How to Build

```bash
cd examples/audio/apu_stream && make
```

## Modules Used

console, dma, text, background, sprite, apustream

The tests (`testing/manifests/audio_apu_stream.toml` and `_pal.toml`) read
APU RAM after 300 frames: the file's first and last bytes, the bytes at an
entry boundary, and the byte after the end, which no entry may write.
