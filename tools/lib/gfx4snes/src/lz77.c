/*
   LZ77 compressor, tag 0x10 (the GBA BIOS "LZ77" stream), read back by
   lzssDecodeRam() and lzssDecodeVram().

   Stream: the tag $10, the decompressed length on 3 bytes (little endian),
   then groups of a flag byte (MSB first, 1 = reference) and eight items: a
   literal byte, or a reference of 2 bytes, 4 bits of length - 3 and 12 bits
   of distance - 1 (big endian). Zeros pad the stream to a multiple of 4.

   The split is optimal: a literal costs 9 bits (the byte and its flag), a
   reference 17 whatever its length and distance, so the shortest stream is
   the cheapest path from the end of the data to its start, over the longest
   match of every position (any shorter length is available at the same
   distance). It replaces (2026-12-03) H. Okumura's binary-tree compressor,
   which took the longest match at each position in turn.

   No reference has a distance of 1: the stream stays "VRAM safe" in the GBA
   BIOS sense, as the previous compressor's was.
*/
#include <stdlib.h>

#include "lz77.h"

#define LZ_TAG          0x10
#define LZ_WINDOW       4096    /* farthest distance: 12 bits of distance - 1 */
#define LZ_MIN_DISTANCE 2
#define LZ_MIN_MATCH    3
#define LZ_MAX_MATCH    18      /* 4 bits of length - 3 */
#define LZ_HASH_SIZE    4096
#define LZ_LITERAL_BITS 9
#define LZ_MATCH_BITS   17

static unsigned int lz_hash(const unsigned char *p)
{
    return ((unsigned int)(p[0] << 8) ^ (unsigned int)(p[1] << 4) ^ p[2]) & (LZ_HASH_SIZE - 1);
}

/* The longest match of every position in the LZ_WINDOW bytes before it, the
   nearest at equal length. head/prev chain the positions of one hash value,
   newest first. */
static void lz_longest(const unsigned char *in, int len, unsigned char *length,
                       unsigned short *distance, int *prev)
{
    int head[LZ_HASH_SIZE];
    int i, j, n, limit;
    unsigned int h;

    for (i = 0; i < LZ_HASH_SIZE; i++)
        head[i] = -1;

    for (i = 0; i < len; i++) {
        length[i] = 0;
        distance[i] = 0;
        if (len - i < LZ_MIN_MATCH)
            continue;
        limit = len - i < LZ_MAX_MATCH ? len - i : LZ_MAX_MATCH;
        h = lz_hash(in + i);
        for (j = head[h]; j >= 0 && i - j <= LZ_WINDOW; j = prev[j]) {
            if (i - j < LZ_MIN_DISTANCE)
                continue;
            for (n = 0; n < limit && in[j + n] == in[i + n]; n++)
                ;
            if (n >= LZ_MIN_MATCH && n > length[i]) {
                length[i] = (unsigned char)n;
                distance[i] = (unsigned short)(i - j);
                if (n == limit)
                    break;
            }
        }
        prev[i] = head[h];
        head[h] = i;
    }
}

int Convert2PicLZ77(unsigned char *bufin, int buflen, unsigned char *bufout, int quietmode)
{
    unsigned char *length, *step;
    unsigned short *distance;
    unsigned int *cost, best, c, value;
    int *prev;
    int i, n, out, flag_at, bit;

    if (buflen <= 0) {
        errorcontinue("size to compress is null");
        return 0;
    }

    length = malloc((size_t)buflen);
    step = malloc((size_t)buflen);
    distance = malloc((size_t)buflen * sizeof(*distance));
    prev = malloc((size_t)buflen * sizeof(*prev));
    cost = malloc(((size_t)buflen + 1) * sizeof(*cost));
    if (length == NULL || step == NULL || distance == NULL || prev == NULL || cost == NULL)
        fatal("can't allocate enough memory for the lz77 compression");

    lz_longest(bufin, buflen, length, distance, prev);

    /* cost[i]: the bits of the cheapest encoding of bufin[i..]; step[i]: how
       many bytes its first item covers (1: a literal). */
    cost[buflen] = 0;
    for (i = buflen - 1; i >= 0; i--) {
        best = cost[i + 1] + LZ_LITERAL_BITS;
        step[i] = 1;
        for (n = LZ_MIN_MATCH; n <= length[i]; n++) {
            c = cost[i + n] + LZ_MATCH_BITS;
            if (c <= best) {        /* at equal size, the longer item: fewer to decode */
                best = c;
                step[i] = (unsigned char)n;
            }
        }
        cost[i] = best;
    }

    bufout[0] = LZ_TAG;
    bufout[1] = (unsigned char)(buflen & 0xFF);
    bufout[2] = (unsigned char)((buflen >> 8) & 0xFF);
    bufout[3] = (unsigned char)((buflen >> 16) & 0xFF);
    out = 4;

    flag_at = 0;
    bit = 0;
    for (i = 0; i < buflen; i += step[i]) {
        if (bit == 0) {
            flag_at = out++;
            bufout[flag_at] = 0;
            bit = 0x80;
        }
        if (step[i] == 1) {
            bufout[out++] = bufin[i];
        } else {
            bufout[flag_at] |= (unsigned char)bit;
            value = (unsigned int)((step[i] - LZ_MIN_MATCH) << 12) | (unsigned int)(distance[i] - 1);
            bufout[out++] = (unsigned char)(value >> 8);
            bufout[out++] = (unsigned char)(value & 0xFF);
        }
        bit >>= 1;
    }

    free(length);
    free(step);
    free(distance);
    free(prev);
    free(cost);

    // return an error if ratio<100
    if (((buflen * 100) / out) < 100) {
        errorcontinue("ratio for compression is not good (%d%%))", ((buflen * 100) / out));
        return 0;
    }

    // The pad bytes up to the 4-byte boundary are part of the output: zero them,
    // the caller's buffer comes from malloc and holds whatever was there before
    // (a Windows build put $04 in the last byte of an example's tile data).
    while (out & 3)
        bufout[out++] = 0;

    if (!quietmode) info("compression Lz77 from %d bytes to %d bytes (ratio %d%%)", buflen, out, ((buflen * 100) / out) - 100);

    return out;
}
