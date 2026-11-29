# Regression inputs from fuzzing

One file per bug the fuzzers found and we fixed, under `<target>/`. `make
-C tools/fuzz replay` runs each through its harness on every push (part of
the sanitizer job): a fixed crash must stay fixed. Name them after the fix
commit or the issue (`itloader/short-header-<sha>.it`). Keep the
directories even when empty — `.keep` files hold them.

## What is here

| Input | Target | Bug |
|---|---|---|
| `itloader/oom-sample-length-3.7GB.it` | smconv's Impulse Tracker loader | a sample header asked for 3.7 GB; the loader now bounds the length by what is left in the file (2026-09-14) |
| `tiled/asan-heap-overflow-trailing-space.tmj` | cute_tiled (tmx2snes) | both scanners skipped whitespace past the end of the caller's buffer, which is not NUL-terminated — heap-buffer-overflow (2026-09-15) |
| `stbimage/ubsan-memcpy-null-empty-idat.png` | stb_image (font2snes) | a zero-length read reached `memcpy` with a NULL source — undefined behaviour (2026-09-15) |
| `stbimage/oom-idat-declares-2GB.png` | stb_image (font2snes) | an 840-byte PNG declared a huge IDAT chunk; the accumulator is grown to the DECLARED length before any byte is read, so stb asked for `realloc(2 GB)`. Bounded by what a memory source can still supply (2026-09-16) |
| `itloader/oom-65535-patterns-4GB.it` | smconv's Impulse Tracker loader | a 2.5 KB file declared 65535 instruments, samples and patterns; the offset tables fell past EOF and every pattern allocated the 64 KB its header claimed. The loader now refuses counts whose offset tables the file cannot hold, and bounds a pattern's length by what is left in the file (2026-09-25) |
| `itloader/slow-65535-of-each-30s.it` | smconv's Impulse Tracker loader | same header lie, 30 s per input; same fix (2026-09-25) |
| `itloader/compressed-block-past-eof.it` | smconv's Impulse Tracker loader | not a fuzzer finding: written by hand with the IT 2.14/2.15 decoder. A compressed block declares 37 bytes and the file ends after 10; every block is checked against what is left of the file before it is read, and the module is refused (2026-10-03) |
| `itloader/compressed-width-overflow.it` | smconv's Impulse Tracker loader | by hand: the first code of the block asks for a 256-bit width (the 8-bit format stops at 9); refused instead of shifting by it (2026-10-03) |
| `itloader/compressed-length-4GB.it` | smconv's Impulse Tracker loader | by hand: a compressed sample declares 4294967280 frames in a 1.8 KB file; the length is bounded by 8 frames per byte left before allocating, and the decoder fails on the block that runs out (2026-10-03) |
| `lodepng/oom-ihdr-declares-17GB.png` | lodepng (gfx4snes, img2snes) | a 114-byte PNG declared 1073741872 x 16 pixels and lodepng reserved the whole raw size before inflating; the reservation is now capped at deflate's 1032:1 expansion (local patch, `tools/common/README.md`) (2026-09-25) |
| `stbimage/asan-alloc-raw-size-wraps-negative.png` | stb_image (font2snes) | a 79-byte PNG declared 45 x 7929880 pixels at 16 bits; the raw size, computed in 32 bits and passed as an `int`, wrapped negative and stb asked `malloc` for 16 EB (refused by the allocator, so font2snes only said "out of memory"); a raw size that does not fit an `int` is now refused as a corrupt PNG (2026-10-06) |
| `tiled/asan-heap-overflow-escape-at-end.tmj` | cute_tiled (tmx2snes) | the colour-string test of a property stepped over the terminator on a backslash ending the buffer — heap-buffer-overflow (2026-11-29) |
