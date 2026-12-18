/*
 * opensnes-apustream — a file to stream into APU RAM -> the entries of the
 * apustream module (lib/include/snes/apustream.h).
 *
 * The module sends an entry of m rows (1..63) as 3m bytes: the pair channel
 * reads the first 2m bytes of the entry's data, the single channel the next
 * m, and the receiver stores both so that APU RAM D..D+3m-1 holds the data
 * as it is in ROM. So the ROM data is the input itself, cut into entries;
 * nothing is reordered. Each entry also needs a header record in the same
 * ROM bank as its data: D (2 bytes), 2m, and a pad byte (--header-bytes 3
 * drops it). Entries with the same D and m share one record.
 *
 * Cutting: entries of --entry-bytes (189 = 63 rows by default), in order
 * from the input's start; the last entry, when fewer bytes are left than a
 * whole row, starts earlier and rewrites the end of the one before with the
 * same bytes (no byte past the input's end is written; an input shorter
 * than that rewind gets its whole rows, then one row ending at its end). --ring N sends the
 * input into a ring of N bytes at --aram: no entry crosses the ring's end,
 * destinations wrap, and the entries of two laps share their records.
 *
 * Output: <stem>.aps (the ROM parts, each <= 32 KB: data then records, one
 * bank each), <stem>.inc (the entry table's declaration and the figures)
 * and <stem>_data.as (the parts and the entry table, in ASSET_SECTIONs).
 */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "cli.h"
#include "incfile.h"

#define PART_BYTES 32768L
#define ROWS_MAX   63
/* First APU RAM byte a stream may write: below it the stock receiver's direct
 * page ($0002-$0016), the SPC700 registers ($00F0-$00FF), the stack page and
 * its resident code at $0200-$02FF (lib/source/apustream_recv.spc700.asm). */
#define ARAM_FREE  0x0300

typedef struct {
    long src;          /* offset in the input */
    int  rows;
    long dest;         /* APU RAM address */
    int  part;
    long data_off;     /* offset of the data in its part */
    long hdr_off;      /* offset of its header record in its part */
} entry;

typedef struct {
    entry *e;
    int    n;
    int    parts;
    long   part_len[256];
    long   records;    /* header records written (shared ones once) */
    long   input_len;
    long   aram, ring;
    int    hdr_bytes, entry_bytes;
} plan;

static int parse_addr(const cli_ctx *ctx, const char *in, const char *name, long deflt, long *out)
{
    const char *s = cli_str(ctx, name, NULL);
    if (!s) { *out = deflt; return CLI_OK; }
    char *end;
    long v = (*s == '$') ? strtol(s + 1, &end, 16) : strtol(s, &end, 0);
    if (!*s || *end || v < 0) {
        cli_error(ctx, in, "--%s %s: a number is expected ($1000, 0x1000 or 4096)", name, s);
        return CLI_REFUSED;
    }
    *out = v;
    return CLI_OK;
}

/* Cut the input into entries and place them in ROM parts. */
static int make_plan(cli_ctx *ctx, const char *in, long len, plan *p)
{
    memset(p, 0, sizeof *p);
    p->input_len = len;
    int rc;
    if ((rc = parse_addr(ctx, in, "aram", 0x1000, &p->aram)) != CLI_OK) return rc;
    if ((rc = parse_addr(ctx, in, "ring", 0, &p->ring)) != CLI_OK) return rc;
    p->hdr_bytes = cli_int(ctx, "header-bytes", 4);
    p->entry_bytes = cli_int(ctx, "entry-bytes", 3 * ROWS_MAX);
    if (p->hdr_bytes != 3 && p->hdr_bytes != 4) {
        cli_error(ctx, in, "--header-bytes %d: 3 or 4", p->hdr_bytes);
        return CLI_REFUSED;
    }
    if (p->entry_bytes < 3 || p->entry_bytes > 3 * ROWS_MAX || p->entry_bytes % 3) {
        cli_error(ctx, in, "--entry-bytes %d: a multiple of 3 from 3 to %d (1 to %d rows of 3 bytes)",
                  p->entry_bytes, 3 * ROWS_MAX, ROWS_MAX);
        return CLI_REFUSED;
    }
    if (len < 3) {
        cli_error(ctx, in, "%ld bytes: an entry is at least one row of 3 bytes", len);
        return CLI_REFUSED;
    }
    if (p->ring) {
        if (p->ring % 3 || p->ring < 3) {
            cli_error(ctx, in, "--ring %ld: a multiple of 3 (whole rows)", p->ring);
            return CLI_REFUSED;
        }
        if (len % 3) {
            cli_error(ctx, in, "%ld bytes into a ring: a multiple of 3 is needed (whole rows; pad the file)", len);
            return CLI_REFUSED;
        }
    }
    long span = p->ring ? p->ring : len;
    if (p->aram < ARAM_FREE) {
        cli_error(ctx, in, "$%04lX: APU RAM $0000-$%04X is the stock receiver's (direct page, the SPC700 "
                  "registers $00F0-$00FF, stack, code at $0200): start at $%04X or above",
                  p->aram, ARAM_FREE - 1, ARAM_FREE);
        return CLI_REFUSED;
    }
    if (p->aram + span > 0x10000) {
        cli_error(ctx, in, "$%04lX + %ld bytes passes the end of APU RAM ($10000)", p->aram, span);
        return CLI_REFUSED;
    }

    long cap = len / 3 + 2;
    p->e = calloc((size_t)cap, sizeof *p->e);
    if (!p->e) { cli_error(ctx, in, "out of memory"); return CLI_IO; }
    for (long src = 0; src < len;) {
        long left = len - src, take = p->entry_bytes;
        if (p->ring) {
            long to_end = p->ring - src % p->ring;
            if (take > to_end) take = to_end;
        }
        if (take > left) take = left;
        if (take % 3 && take > 3 && (take + 2) / 3 * 3 > len)
            take -= take % 3;                   /* too short to start earlier: whole rows, then one row back */
        entry *e = &p->e[p->n++];
        if (take % 3) {                         /* the end: start earlier, whole rows */
            long t = (take + 2) / 3 * 3;
            e->src = len - t;
            take = left;
            e->rows = (int)(t / 3);
        } else {
            e->src = src;
            e->rows = (int)(take / 3);
        }
        e->dest = p->aram + (p->ring ? e->src % p->ring : e->src);
        src += take;
    }

    /* parts: whole entries' data, then their records (shared within a part) */
    int first = 0;
    while (first < p->n) {
        if (p->parts == 256) { cli_error(ctx, in, "more than 256 ROM parts (8 MB)"); return CLI_REFUSED; }
        int part = p->parts++;
        long data = 0;
        int last = first, nrec = 0;
        /* grow while data + distinct records fit */
        while (last < p->n) {
            entry *e = &p->e[last];
            int shared = 0;
            for (int k = first; k < last && !shared; k++)
                shared = p->e[k].dest == e->dest && p->e[k].rows == e->rows;
            long need = data + 3L * e->rows + (long)(nrec + !shared) * p->hdr_bytes;
            if (need > PART_BYTES) break;
            e->part = part;
            e->data_off = data;
            data += 3L * e->rows;
            nrec += !shared;
            last++;
        }
        long rec = data;
        for (int k = first; k < last; k++) {
            entry *e = &p->e[k];
            e->hdr_off = -1;
            for (int j = first; j < k; j++)
                if (p->e[j].dest == e->dest && p->e[j].rows == e->rows) { e->hdr_off = p->e[j].hdr_off; break; }
            if (e->hdr_off < 0) { e->hdr_off = rec; rec += p->hdr_bytes; p->records++; }
        }
        p->part_len[part] = rec;
        first = last;
    }
    return CLI_OK;
}

static long part_base(const plan *p, int part)
{
    /* every part but the last padded to 32 KB: incfile_write_blob cuts there */
    (void)p;
    return (long)part * PART_BYTES;
}

static int write_outputs(cli_ctx *ctx, const char *in, const unsigned char *data, const char *outbase,
                         const char *ident, const plan *p)
{
    long total = part_base(p, p->parts - 1) + p->part_len[p->parts - 1];
    unsigned char *rom = calloc((size_t)total, 1);
    if (!rom) { cli_error(ctx, in, "out of memory"); return CLI_IO; }
    for (int k = 0; k < p->n; k++) {
        const entry *e = &p->e[k];
        long b = part_base(p, e->part);
        memcpy(rom + b + e->data_off, data + e->src, 3 * (size_t)e->rows);
        unsigned char *r = rom + b + e->hdr_off;
        r[0] = (unsigned char)(e->dest & 255);
        r[1] = (unsigned char)(e->dest >> 8);
        r[2] = (unsigned char)(2 * e->rows);
        if (p->hdr_bytes == 4) r[3] = 0;
    }
    char path[1200];
    snprintf(path, sizeof path, "%s.aps", outbase);
    int rc = cli_write_file(ctx, path, rom, (size_t)total);
    free(rom);
    if (rc != CLI_OK) return rc;

    snprintf(path, sizeof path, "%s.inc", outbase);
    FILE *f = fopen(path, "w");
    if (!f) { cli_error(ctx, in, "cannot write %s", path); return CLI_IO; }
    fprintf(f, "/* %s.inc — generated by %s %s; do not edit. The data labels live in %s_data.as,\n"
               " * which the build gathers into assets_gen.asm (docs/tools/CONVENTIONS.md).\n"
               " * apuStreamPush(&%s_entries[i], tick) for i = 0 .. %s_ENTRIES - 1, in order. */\n"
               "#ifndef ASSET_%s_INC\n#define ASSET_%s_INC\n\n#include <snes/apustream.h>\n\n",
            ident, ctx->tool->name, ctx->tool->version, ident, ident, ident, ident, ident);
    fprintf(f, "/* %ld bytes to APU RAM $%04lX", p->input_len, p->aram);
    if (p->ring) fprintf(f, " (a ring of %ld bytes)", p->ring);
    fprintf(f, ", %d entries, %ld header records of %d bytes, %d ROM part%s */\n",
            p->n, p->records, p->hdr_bytes, p->parts, p->parts == 1 ? "" : "s");
    fprintf(f, "#define %s_ENTRIES  %d\n#define %s_BYTES    %ldU\n#define %s_ARAM     0x%04lX\n",
            ident, p->n, ident, p->input_len, ident, p->aram);
    if (p->ring) fprintf(f, "#define %s_RING     %ldU\n", ident, p->ring);
    fprintf(f, "\nextern const ApuStreamEntry %s_entries[%d];\n\n#endif\n", ident, p->n);
    fclose(f);

    snprintf(path, sizeof path, "%s_data.as", outbase);
    f = fopen(path, "w");
    if (!f) { cli_error(ctx, in, "cannot write %s", path); return CLI_IO; }
    fprintf(f, "; %s_data.as — generated by %s %s; one ASSET_SECTION per blob, .include it from assets_gen.asm (the build does)\n\n",
            ident, ctx->tool->name, ctx->tool->version);
    char blob[1300];
    snprintf(blob, sizeof blob, "%s.aps", outbase);
    incfile_write_blob(f, ident, "stream", blob);
    fprintf(f, "; ApuStreamEntry: header record, data (in the same bank), bank, rows\n"
               "ASSET_SECTION \"%s_entries\"\n%s_entries:\n", ident, ident);
    for (int k = 0; k < p->n; k++) {
        const entry *e = &p->e[k];
        char lab[300];
        if (e->part) snprintf(lab, sizeof lab, "%s_stream_%d", ident, e->part);
        else snprintf(lab, sizeof lab, "%s_stream", ident);
        fprintf(f, "    .dw %s+%ld, %s+%ld\n    .db :%s, %d    ; $%04lX\n",
                lab, e->hdr_off, lab, e->data_off, lab, e->rows, e->dest);
    }
    fprintf(f, "%s_entries_end:\n.ENDS\n", ident);
    fclose(f);
    return CLI_OK;
}

static void report(cli_ctx *ctx, const char *in, const plan *p, const char *outbase)
{
    long rom = 0;
    for (int i = 0; i < p->parts; i++) rom += p->part_len[i];
    long rows = 0;
    for (int k = 0; k < p->n; k++) rows += p->e[k].rows;
    if (ctx->json) {
        cli_json_object(ctx, NULL);
        cli_json_str(ctx, "input", in);
        cli_json_int(ctx, "bytes", p->input_len);
        cli_json_int(ctx, "aram", p->aram);
        cli_json_int(ctx, "ring", p->ring);
        cli_json_int(ctx, "entries", p->n);
        cli_json_int(ctx, "rows", rows);
        cli_json_int(ctx, "header_records", p->records);
        cli_json_int(ctx, "header_bytes", p->hdr_bytes);
        cli_json_int(ctx, "rom_parts", p->parts);
        cli_json_int(ctx, "rom_bytes", rom);
        cli_json_int(ctx, "table_bytes", 6L * p->n);
        if (outbase) {
            char path[1200];
            const char *exts[] = { ".aps", ".inc", "_data.as" };
            cli_json_array(ctx, "outputs");
            for (int i = 0; i < 3; i++) {
                snprintf(path, sizeof path, "%s%s", outbase, exts[i]);
                cli_json_object(ctx, NULL); cli_json_str(ctx, "path", path); cli_json_close(ctx);
            }
            cli_json_close(ctx);
        }
        cli_json_close(ctx);
    } else if (!ctx->quiet) {
        printf("%s: %ld bytes to $%04lX", in, p->input_len, p->aram);
        if (p->ring) printf(" (ring of %ld)", p->ring);
        printf(": %d entries (%ld rows), %ld header records of %d bytes; ROM %ld bytes in %d part%s, table %ld bytes\n",
               p->n, rows, p->records, p->hdr_bytes, rom, p->parts, p->parts == 1 ? "" : "s", 6L * p->n);
    }
}

#define OPT_ARAM    { "aram", 0, CLI_STR, "ADDR", "APU RAM address of the first byte ($1000, 0x1000 or 4096)", "$1000" }
#define OPT_RING    { "ring", 0, CLI_STR, "BYTES", "stream into a ring of BYTES at --aram (a multiple of 3); 0 = no ring", "0" }
#define OPT_ENTRY   { "entry-bytes", 0, CLI_INT, "N", "bytes an entry, a multiple of 3 from 3 to 189", "189" }
#define OPT_HEADER  { "header-bytes", 0, CLI_INT, "N", "bytes a header record: 4 (with a pad byte) or 3", "4" }
static const cli_opt pack_opts[] = { OPT_ARAM, OPT_RING, OPT_ENTRY, OPT_HEADER, CLI_OPT_OUT, CLI_OPT_SAVE };
static const cli_opt inspect_opts[] = { OPT_ARAM, OPT_RING, OPT_ENTRY, OPT_HEADER };

static int one(cli_ctx *ctx, const char *in, int pack)
{
    int rc = cli_load_settings(ctx, in);
    if (rc != CLI_OK) return rc;
    size_t len;
    unsigned char *data = cli_read_file(ctx, in, &len);
    if (!data) return CLI_IO;
    plan p;
    rc = make_plan(ctx, in, (long)len, &p);
    char outbase[1024], ident[256];
    if (rc == CLI_OK && pack) {
        if (cli_output_path(ctx, in, "", outbase, sizeof outbase) != CLI_OK) rc = CLI_IO;
        else {
            cli_ident(in, ident, sizeof ident);
            rc = write_outputs(ctx, in, data, outbase, ident, &p);
            if (rc == CLI_OK && cli_has(ctx, "save")) rc = cli_save_settings(ctx, in);
        }
    }
    if (rc == CLI_OK) report(ctx, in, &p, pack ? outbase : NULL);
    free(p.e);
    free(data);
    return rc;
}

static int run_each(cli_ctx *ctx, int pack)
{
    int worst = CLI_OK;
    if (ctx->json) { cli_json_begin(ctx); cli_json_array(ctx, "streams"); }
    for (int i = 0; i < ctx->nargs; i++) {
        int rc = one(ctx, ctx->args[i], pack);
        if (rc != CLI_OK && ctx->json) {
            cli_json_object(ctx, NULL); cli_json_str(ctx, "input", ctx->args[i]); cli_json_int(ctx, "error", rc); cli_json_close(ctx);
        }
        if (rc > worst) worst = rc;
    }
    if (ctx->json) cli_json_end(ctx);
    return worst;
}

static int run_pack(cli_ctx *ctx) { return run_each(ctx, 1); }
static int run_inspect(cli_ctx *ctx) { return run_each(ctx, 0); }

static const cli_cmd cmds[] = {
    { "pack", "a file -> the entries of the apustream module: ROM parts (.aps), the entry table (_data.as) and its declaration (.inc)",
      pack_opts, CLI_N(pack_opts), "pack res/samples.bin --aram $2000 --save", 1, run_pack },
    { "inspect", "what packing a file gives: entries, rows, header records, ROM bytes", inspect_opts, CLI_N(inspect_opts),
      "inspect res/samples.bin --ring 4608", 1, run_inspect },
};

int main(int argc, char **argv)
{
    static const cli_tool tool = {
        "opensnes-apustream", TOOL_VERSION, "a file to stream into APU RAM -> entries for the apustream module", cmds, CLI_N(cmds),
    };
    return cli_main(&tool, argc, argv);
}
