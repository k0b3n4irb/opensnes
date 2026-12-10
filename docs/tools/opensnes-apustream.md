# opensnes-apustream — a file to stream into APU RAM {#tools_opensnes_apustream}

The converter of the `apustream` library module (@ref audio_apustream), in
the `opensnes-*` family (@ref tools_conventions). The module sends entries
of up to 63 rows of 3 bytes to APU RAM by HDMA; this tool cuts a file into
those entries and writes what the module reads: the ROM data, one header
record per entry, and the entry table.

## Pack

```sh
opensnes-apustream pack res/voice.bin                    # to APU RAM $1000
opensnes-apustream pack res/voice.bin --aram '$2000'     # $2000, 0x2000 or 8192
opensnes-apustream pack res/loop.bin --ring 4608         # into a ring of 4608 bytes at --aram
opensnes-apustream pack res/voice.bin --save             # writes res/voice.bin.toml
```

In a project, the settings file beside the file does it at every build:

```toml
# res/voice.bin.toml
tool = "opensnes-apustream"

[pack]
aram = "$2000"
```

| Option | Default | Meaning |
|---|---|---|
| `--aram ADDR` | `$1000` | APU RAM address of the file's first byte; `$0300` or above (refused lower: the stock receiver's direct page and code, the SPC700's registers at `$00F0-$00FF`) |
| `--ring BYTES` | 0 (no ring) | send the file into a ring of BYTES (a multiple of 3) at `--aram`: no entry crosses the ring's end, destinations wrap |
| `--entry-bytes N` | 189 | bytes an entry, a multiple of 3 from 3 to 189 (63 rows) |
| `--header-bytes N` | 4 | bytes a header record: 4 (destination, 2m, a pad byte) or 3 |
| `-o DIR`, `--out DIR` | beside the input | where the outputs go |

**How the file is cut.** Entries of `--entry-bytes`, in order. When the
end of the file leaves less than a whole row, the last entry starts up to
2 bytes earlier and rewrites the end of the entry before it with the same
bytes: nothing past the file's end is written in APU RAM. A file shorter
than 3 bytes is refused. A ring needs a file of whole rows.

**Header records.** Each entry's record (destination, then twice its row
count, then a pad byte) is in the same ROM bank as its data. Entries with
the same destination and the same size share one record: two laps of a
ring store their records once. The pad byte is never read: `--header-bytes 3`
drops it, and the module's bench measured the same bytes and the same
throughput with 3 and 4 (1 byte saved per record, under 1 % of the data).

**ROM parts.** Data and records go in parts of at most 32 KB, one ROM bank
each, whole entries only.

## Outputs

For `res/voice.bin`:

| File | What |
|---|---|
| `res/voice.aps` | the ROM parts, each padded to 32 KB but the last |
| `res/voice_data.as` | the parts (`voice_stream`, `voice_stream_1`, …) and the entry table `voice_entries`, in `ASSET_SECTION`s; the build gathers it |
| `res/voice.inc` | `extern const ApuStreamEntry voice_entries[];`, `voice_ENTRIES`, `voice_BYTES`, `voice_ARAM` (and `voice_RING`) |

```c
#include <snes/apustream.h>
#include "res/voice.inc"

for (i = 0; i < voice_ENTRIES; i++)          /* as the queue has room: apuStreamFree() */
    apuStreamPush(&voice_entries[i], 0);
```

## Inspect

```sh
opensnes-apustream inspect res/voice.bin --json
```

prints the entries, rows, header records, ROM bytes and the table's size,
without writing anything.

## Tests

`tools/opensnes-apustream/tests/run_golden.py`: the outputs of a 1 000-byte
file byte for byte, and every other pack (rings, three ROM parts, 3-byte
records, the shortest files) decoded the way the receiver stores it and
compared with the input; the refusals name their limit.
