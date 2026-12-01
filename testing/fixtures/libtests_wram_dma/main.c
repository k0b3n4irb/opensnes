/**
 * @file main.c
 * @brief Fixture: library copies whose source is in WRAM.
 *
 * The console cannot DMA from WRAM to the WRAM data port ($2180): nothing
 * is written. Two library routines copied a caller's data into WRAM that
 * way:
 *
 * - objLoadObjects() copied the object table into its own buffer. Four
 *   tables, each with values no other table has: in ROM (the control), in
 *   plain C RAM, in FAR RAM (bank $7E), in bank $7F. Each table names three
 *   objects of type 1, whose init callback notes its five arguments.
 * - the tilering staging copy brought each new character from its part to
 *   the staging buffer. A map of 8 x 4 characters, a window of 4 x 4, a
 *   ring of 32 slots; part 0 of the characters is in ROM, part 1 is, in
 *   turn, in ROM (the control), plain C RAM, FAR RAM, bank $7F. The first
 *   screen (direct mode: DMA to VRAM) shows only part-1 characters; the
 *   camera then moves four columns right, one a frame, and each column
 *   mixes the parts differently within the frame: two of part 1 then two
 *   of part 0; alternating; four of part 1; four of part 0. At the end the
 *   VRAM of every character's slot is read back.
 *
 * Results (u16, bank 0): per scenario s (0 ROM, 1 plain RAM, 2 FAR, 3 $7F)
 * the words that differ, the calls seen, the bytes that differ in VRAM
 * (first screen, direct mode; then the four columns, staging), the bytes
 * of the staging buffer that differ, and the ring's starved / refused
 * counts. testing/manifests/
 * libtest_wram_dma.toml asserts them.
 */
#include <snes.h>
#include <snes/object.h>
#include <snes/tilering.h>
#include <snes/vramqueue.h>

/*============================================================================
 * Data
 *============================================================================*/

extern const u8 tr_rom0[];          /* data.asm: part 0, salt 0 */
extern const u8 tr_rom1[];          /* data.asm: part 1 of the ROM control, salt 1 */
extern FAR u8 tr_chars_7f[];        /* data.asm: 1024 bytes in bank $7F */
extern FAR u16 ob_table_7f[];       /* data.asm: 16 words in bank $7F */

u8 tr_chars_low[1024];              /* plain C RAM */
FAR u8 tr_chars_far[1024];          /* bank $7E */

u16 ob_table_low[16];
FAR u16 ob_table_far[16];

/** @brief the byte i of character k of a part filled with salt */
static u8 pat(u16 salt, u16 k, u16 i)
{
    return (u8)(k * 13 + i * 3 + salt * 0x5B);
}

/*============================================================================
 * Results
 *============================================================================*/

u16 r_ob_bad[4];        /* argument words that differ from the table */
u16 r_ob_calls[4];      /* init calls seen: 3 */
u16 r_tr_fill_bad[4];   /* VRAM bytes that differ, first screen (direct mode) */
u16 r_tr_bad[4];        /* VRAM bytes that differ, columns 4-7 (staging) */
u16 r_tr_stage_bad[4];  /* staging bytes of the last column that differ */
u16 r_tr_missing[4];    /* map characters with no slot at the end */
u16 r_tr_starved[4];
u16 r_tr_refused[4];
u16 r_done;

/*============================================================================
 * objLoadObjects
 *============================================================================*/

static u16 ob_seen[16];
static u16 ob_n;

static void ob_init(u16 xp, u16 yp, u16 type, u16 minx, u16 maxx)
{
    if (ob_n < 3) {
        u16 *p = ob_seen + ob_n * 5;
        p[0] = xp;
        p[1] = yp;
        p[2] = type;
        p[3] = minx;
        p[4] = maxx;
    }
    ob_n++;
}

/** @brief the table of scenario s, word w (16 words: 3 entries, $FFFF) */
static u16 ob_word(u16 s, u16 w)
{
    u16 e = w / 5, f = w - e * 5;
    if (w >= 15)
        return 0xFFFF;
    if (f == 2)
        return 1;                    /* type 1 */
    return 0x100 * (s + 1) + e * 0x10 + f;
}

static const u16 ob_table_rom[16] = {
    0x100, 0x101, 1, 0x103, 0x104,
    0x110, 0x111, 1, 0x113, 0x114,
    0x120, 0x121, 1, 0x123, 0x124,
    0xFFFF
};

static void ob_check(u16 s, const u8 *table)
{
    u16 i, bad = 0;
    for (i = 0; i < 16; i++)
        ob_seen[i] = 0;
    ob_n = 0;
    objLoadObjects(table);
    for (i = 0; i < 15; i++)
        if (ob_seen[i] != ob_word(s, i))
            bad++;
    r_ob_bad[s] = bad;
    r_ob_calls[s] = ob_n;
}

static void test_objects(void)
{
    u16 i;
    objInitEngine();
    objInitFunctions(1, ob_init, 0, 0);
    for (i = 0; i < 16; i++) {
        ob_table_low[i] = ob_word(1, i);
        ob_table_far[i] = ob_word(2, i);
        ob_table_7f[i] = ob_word(3, i);
    }
    ob_check(0, (const u8 *)ob_table_rom);
    ob_check(1, (const u8 *)ob_table_low);
    ob_check(2, (const u8 *)ob_table_far);
    ob_check(3, (const u8 *)ob_table_7f);
}

/*============================================================================
 * tilering staging
 *============================================================================*/

#define P1 1024
/* column-major: the cells of column x, rows 0-3 */
static const u16 tr_map[32] = {
    P1 + 0, P1 + 1, P1 + 2, P1 + 3,         /* columns 0-3: part 1 (the fill) */
    P1 + 4, P1 + 5, P1 + 6, P1 + 7,
    P1 + 8, P1 + 9, P1 + 10, P1 + 11,
    P1 + 12, P1 + 13, P1 + 14, P1 + 15,
    P1 + 16, P1 + 17, 18, 19,               /* column 4: part 1 then part 0 */
    20, P1 + 21, 22, P1 + 23,               /* column 5: alternating */
    P1 + 24, P1 + 25, P1 + 26, P1 + 27,     /* column 6: part 1 */
    28, 29, 30, 31,                         /* column 7: part 0 */
};
/* the map is read row by row: tr_rows[y][x] = tr_map[x * 4 + y] */
static const u16 tr_rows[4][8] = {
    { P1 + 0, P1 + 4, P1 + 8, P1 + 12, P1 + 16, 20, P1 + 24, 28 },
    { P1 + 1, P1 + 5, P1 + 9, P1 + 13, P1 + 17, P1 + 21, P1 + 25, 29 },
    { P1 + 2, P1 + 6, P1 + 10, P1 + 14, 18, 22, P1 + 26, 30 },
    { P1 + 3, P1 + 7, P1 + 11, P1 + 15, 19, P1 + 23, P1 + 27, 31 },
};
static const u8 tr_header[22] = {
    0x54, 0x52, 0, 0,       /* magic "TR" */
    8, 0, 4, 0,             /* width, height */
    0x20, 0x04, 4, 0,       /* chars 1056, rows a part */
    4, 0, 4, 0,             /* window 4 x 4 */
    4, 0, 4, 0, 16, 0,      /* worst row, column, window */
};
static const u8 tr_charpal[1056];
static const u8 *const tr_map_parts[1] = { (const u8 *)tr_rows };

static const u8 *tr_char_parts[2];
static TileRingMap tr_world;
static TileRing ring;
FAR u16 tr_slot_of[1056];
FAR u16 tr_char_of[32];
FAR u8 tr_refs[32];
FAR u8 tr_staging[TILERING_STAGING_BYTES(4, 4)];

/** @brief the salt of character c in scenario s */
static u16 tr_salt(u16 s, u16 c)
{
    return (c & P1) ? s + 1 : 0;
}

static void vram_wait_flush(void)
{
    WaitForVBlank();
    vramQueueFlush();
}

static void test_tilering_one(u16 s, const u8 *part1)
{
    u16 i, j, bad = 0, fill_bad = 0, missing = 0;
    for (i = 0; i < sizeof(tr_staging); i++)
        tr_staging[i] = 0;
    tr_char_parts[0] = tr_rom0;
    tr_char_parts[1] = part1;
    tr_world.header = tr_header;
    tr_world.charpal = tr_charpal;
    tr_world.char_parts = (const u8 *const *)tr_char_parts;
    tr_world.map_parts = tr_map_parts;
    tileRingInit(&ring, &tr_world, 0x0000, 0, 32, 0x1000,
                 tr_slot_of, tr_char_of, tr_refs, tr_staging);
    tileRingFill(&ring, 0, 0);
    for (i = 1; i <= 4; i++) {
        tileRingUpdate(&ring, i * 8, 0);
        vram_wait_flush();
    }
    /* the last column (part 0, ROM) is in staging, in row order */
    r_tr_stage_bad[s] = 0;
    for (i = 0; i < 4; i++)
        for (j = 0; j < 32; j++)
            if (tr_staging[i * 32 + j] != pat(0, 28 + i, j))
                r_tr_stage_bad[s]++;
    /* every character of the map, read back from its slot in VRAM: one a
     * frame, just after the NMI, so that no NMI moves the VRAM address
     * while the 32 bytes are read */
    for (i = 0; i < 32; i++) {
        u16 c = tr_map[i], slot = tr_slot_of[c];
        if (slot == TILERING_NONE) {
            missing++;
            continue;
        }
        WaitForVBlank();
        REG_VMAIN = 0x80;
        REG_VMADDL = (u8)(slot << 4);
        REG_VMADDH = (u8)(slot >> 4);
        /* the read buffer is refilled before the address steps: the first
         * pair read gives the first word, and so does the second */
        (void)REG_RDVRAML;
        (void)REG_RDVRAMH;
        for (j = 0; j < 32; j += 2) {
            u8 lo = REG_RDVRAML, hi = REG_RDVRAMH;
            u16 d = (lo != pat(tr_salt(s, c), c & 1023, j))
                  + (hi != pat(tr_salt(s, c), c & 1023, j + 1));
            if (i < 16)
                fill_bad += d;
            else
                bad += d;
        }
    }
    r_tr_fill_bad[s] = fill_bad;
    r_tr_bad[s] = bad;
    r_tr_missing[s] = missing;
    r_tr_starved[s] = ring.starved;
    r_tr_refused[s] = ring.refused;
}

static void test_tilering(void)
{
    u16 i;
    for (i = 0; i < 1024; i++) {
        u16 k = i >> 5, b = i & 31;
        tr_chars_low[i] = pat(2, k, b);
        tr_chars_far[i] = pat(3, k, b);
        tr_chars_7f[i] = pat(4, k, b);
    }
    test_tilering_one(0, tr_rom1);
    test_tilering_one(1, tr_chars_low);
    test_tilering_one(2, (const u8 *)tr_chars_far);
    test_tilering_one(3, (const u8 *)tr_chars_7f);
}

int main(void)
{
    consoleInit();
    test_objects();
    test_tilering();
    r_done = 0xD0E5;
    while (1)
        WaitForVBlank();
    return 0;
}
