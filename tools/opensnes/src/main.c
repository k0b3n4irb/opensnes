/*
 * opensnes — the project tool of the OpenSNES SDK.
 *
 *   opensnes init <name> [--template blank|game]
 *   opensnes build [--clean]
 *   opensnes clean
 *   opensnes run [--emulator NAME]
 *   opensnes test [--update]
 *   opensnes doctor [--json]
 *   opensnes upgrade [-q] [--removed-only] <folder-or-file>...
 *
 * A compiled program since 2026-10-06 (it was a shell script,
 * scripts/opensnes): the game developer's zip holds binaries only
 * (.claude/rules/two_audiences.md). It drives `make` in the project — the
 * build itself is make/common.mk — and finds the SDK from $OPENSNES_HOME,
 * then from its own place (<sdk>/bin/opensnes), then by walking up from
 * the current directory.
 */
#include <ctype.h>
#include <limits.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#ifdef _WIN32
#include <direct.h>
#include <fcntl.h>
#include <io.h>
#include <process.h>
#include <windows.h>
#define os_mkdir(p) _mkdir(p)
#define os_getcwd _getcwd
#define PATH_LIST_SEP ';'
#define DEVNULL "NUL"
#define EXE ".exe"
#else
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <sys/wait.h>
#include <unistd.h>
#ifdef __APPLE__
#include <mach-o/dyld.h>
#endif
#define os_mkdir(p) mkdir(p, 0777)
#define os_getcwd getcwd
#define PATH_LIST_SEP ':'
#define DEVNULL "/dev/null"
#define EXE ""
#endif

#include "cli.h"
#include "templates.h"

#define PATHN 2048

static const char *g_argv0;

/* ================================================================= paths */

static void slashes(char *p) { for (; *p; p++) if (*p == '\\') *p = '/'; }

static int is_file(const char *p) { struct stat st; return stat(p, &st) == 0 && (st.st_mode & S_IFMT) == S_IFREG; }
static int is_dir(const char *p)  { struct stat st; return stat(p, &st) == 0 && (st.st_mode & S_IFMT) == S_IFDIR; }

/* An executable at `path` (with .exe on Windows); the path found goes to out. */
static int is_exe(const char *path, char *out, size_t n)
{
    const char *suffix[2] = { "", EXE };
    for (int i = 0; i < 2; i++) {
        char p[PATHN];
        snprintf(p, sizeof p, "%s%s", path, suffix[i]);
#ifdef _WIN32
        if (is_file(p)) { if (out) snprintf(out, n, "%s", p); return 1; }
#else
        if (is_file(p) && access(p, X_OK) == 0) { if (out) snprintf(out, n, "%s", p); return 1; }
#endif
        if (!*EXE) break;
    }
    return 0;
}

/* `name` on the PATH (what `command -v` answers). */
static int which(const char *name, char *out, size_t n)
{
    if (strchr(name, '/') || strchr(name, '\\')) return is_exe(name, out, n);
    const char *path = getenv("PATH");
    if (!path) return 0;
    for (const char *p = path; *p;) {
        const char *e = strchr(p, PATH_LIST_SEP);
        size_t len = e ? (size_t)(e - p) : strlen(p);
        if (len) {
            char cand[PATHN];
            snprintf(cand, sizeof cand, "%.*s/%s", (int)len, p, name);
            if (is_exe(cand, out, n)) { if (out) slashes(out); return 1; }
        }
        p += len + (e ? 1 : 0);
    }
    return 0;
}

static int abs_path(const char *p, char *out, size_t n)
{
#ifdef _WIN32
    if (!_fullpath(out, p, n)) return 0;
#else
    char buf[PATH_MAX > PATHN ? PATH_MAX : PATHN];
    if (!realpath(p, buf)) return 0;
    snprintf(out, n, "%s", buf);
#endif
    slashes(out);
    return 1;
}

static void parent_of(char *p)
{
    char *s = strrchr(p, '/');
    if (s && s != p && !(s == p + 2 && p[1] == ':')) *s = '\0';
    else if (s) s[1] = '\0';
    else *p = '\0';
}

/* A path as the project's make reads it. Under MSYS2 (MSYSTEM set) make is
 * the MSYS one, to which "C:/x" in a rule is a target named C with a
 * dependency: it wants "/c/x". Elsewhere the path is already right. */
static void make_path(const char *in, char *out, size_t n)
{
#ifdef _WIN32
    if (getenv("MSYSTEM") && isalpha((unsigned char)in[0]) && in[1] == ':' && (in[2] == '/' || in[2] == '\\')) {
        snprintf(out, n, "/%c%s", tolower((unsigned char)in[0]), in + 2);
        slashes(out);
        return;
    }
#endif
    snprintf(out, n, "%s", in);
}

static const char *leaf_of(const char *p)
{
    const char *b = p;
    for (const char *q = p; *q; q++) if ((*q == '/' || *q == '\\') && q[1]) b = q + 1;
    return b;
}

/* Where this program is, for <sdk>/bin/opensnes. */
static int self_path(char *out, size_t n)
{
#if defined(_WIN32)
    DWORD r = GetModuleFileNameA(NULL, out, (DWORD)n);
    if (r == 0 || r >= n) return 0;
    slashes(out);
    return 1;
#elif defined(__APPLE__)
    char buf[PATHN];
    uint32_t sz = sizeof buf;
    if (_NSGetExecutablePath(buf, &sz) != 0) return 0;
    return abs_path(buf, out, n);
#else
    if (abs_path("/proc/self/exe", out, n)) return 1;
    char found[PATHN];
    return g_argv0 && which(g_argv0, found, sizeof found) && abs_path(found, out, n);
#endif
}

static int has_common_mk(const char *dir)
{
    char p[PATHN];
    snprintf(p, sizeof p, "%s/make/common.mk", dir);
    return is_file(p);
}

/* Walk up from the current directory until `match(dir)`. */
static int walk_up(int (*match)(const char *), char *out, size_t n)
{
    char d[PATHN];
    if (!os_getcwd(d, sizeof d)) return 0;
    slashes(d);
    for (;;) {
        if (match(d)) { snprintf(out, n, "%s", d); return 1; }
        char before[PATHN];
        snprintf(before, sizeof before, "%s", d);
        parent_of(d);
        if (!*d || strcmp(before, d) == 0) return 0;
    }
}

static int find_sdk(char *out, size_t n)
{
    const char *home = getenv("OPENSNES_HOME");
    if (home && *home && has_common_mk(home) && abs_path(home, out, n)) return 1;
    char self[PATHN];
    if (self_path(self, sizeof self)) {
        parent_of(self);      /* <sdk>/bin */
        parent_of(self);      /* <sdk> */
        if (has_common_mk(self)) { snprintf(out, n, "%s", self); return 1; }
    }
    return walk_up(has_common_mk, out, n);
}

static int require_sdk(cli_ctx *ctx, char *out, size_t n)
{
    if (find_sdk(out, n)) return 1;
    cli_error(ctx, NULL, "cannot find the OpenSNES SDK — set OPENSNES_HOME, or run the opensnes of the SDK's bin/");
    return 0;
}

/* A project: a Makefile that includes common.mk. */
static int is_project(const char *dir)
{
    char p[PATHN], line[1024];
    snprintf(p, sizeof p, "%s/Makefile", dir);
    FILE *f = fopen(p, "r");
    if (!f) return 0;
    int found = 0;
    while (!found && fgets(line, sizeof line, f)) {
        const char *s = line;
        while (*s == ' ' || *s == '-') s++;      /* `include` or `-include` */
        found = strncmp(s, "include", 7) == 0 && strstr(s, "make/common.mk") != NULL;
    }
    fclose(f);
    return found;
}

static int require_project(cli_ctx *ctx, char *out, size_t n)
{
    if (walk_up(is_project, out, n)) return 1;
    cli_error(ctx, NULL, "no OpenSNES project here (a Makefile that includes make/common.mk) — `opensnes init <name>` makes one");
    return 0;
}

/* Run a program with its arguments and no shell between: a path that holds
 * $, a backquote, a quote or a space reaches the program as it is, and is
 * never read as a command (audit 07-3, 2026-10-17: a project folder named
 * p$(touch x) ran touch). Returns the program's exit code, or -1 when it
 * could not be started. to_stderr sends its stdout to our stderr; line, when
 * not NULL, receives the first line of its stdout instead, and its stderr
 * goes nowhere. */
#ifdef _WIN32
/* One argument as the C runtime of the child splits it back: quoted, with
 * the backslashes before a quote doubled and the quote escaped. */
static void win_quote(const char *in, char *out, size_t n)
{
    size_t o = 0;
    if (n < 3) { if (n) out[0] = '\0'; return; }
    out[o++] = '"';
    for (const char *c = in; *c && o + 4 < n; c++) {
        size_t bs = 0;
        while (*c == '\\') { bs++; c++; }
        if (*c == '\0' || *c == '"') bs *= 2;      /* doubled before a quote or the closing one */
        while (bs-- && o + 4 < n) out[o++] = '\\';
        if (*c == '\0') break;
        if (*c == '"') out[o++] = '\\';
        out[o++] = *c;
    }
    out[o++] = '"';
    out[o] = '\0';
}

static int run_argv(const char *const argv[], int to_stderr, char *line, size_t n)
{
    static char quoted[16][PATHN + 64];
    const char *q[17];
    int i, fd[2] = {-1, -1}, saved_out = -1, saved_err = -1;
    intptr_t rc;
    for (i = 0; argv[i] && i < 16; i++) { win_quote(argv[i], quoted[i], sizeof quoted[i]); q[i] = quoted[i]; }
    q[i] = NULL;
    if (line) line[0] = '\0';
    fflush(stdout);
    fflush(stderr);
    if (line) {
        if (_pipe(fd, 4096, _O_BINARY) != 0) return -1;
        saved_out = _dup(1); saved_err = _dup(2);
        _dup2(fd[1], 1);
        int nul = _open(DEVNULL, _O_WRONLY);
        if (nul >= 0) { _dup2(nul, 2); _close(nul); }
        _close(fd[1]);
    } else if (to_stderr) {
        saved_out = _dup(1);
        _dup2(2, 1);
    }
    rc = _spawnvp(line ? _P_NOWAIT : _P_WAIT, argv[0], q);
    if (saved_out >= 0) { _dup2(saved_out, 1); _close(saved_out); }
    if (saved_err >= 0) { _dup2(saved_err, 2); _close(saved_err); }
    if (line) {
        FILE *f = _fdopen(fd[0], "r");
        if (f) {
            char buf[256];
            if (rc != -1 && fgets(line, (int)n, f)) line[strcspn(line, "\r\n")] = '\0';
            while (fread(buf, 1, sizeof buf, f) > 0) {}
            fclose(f);
        } else _close(fd[0]);
        if (rc == -1) return -1;
        int st;
        if (_cwait(&st, rc, 0) == -1) return -1;
        return st;
    }
    return rc == -1 ? -1 : (int)rc;
}
#else
static int run_argv(const char *const argv[], int to_stderr, char *line, size_t n)
{
    int fd[2] = {-1, -1}, st;
    if (line) {
        line[0] = '\0';
        if (pipe(fd) != 0) return -1;
    }
    fflush(stdout);
    fflush(stderr);
    pid_t pid = fork();
    if (pid < 0) {
        if (line) { close(fd[0]); close(fd[1]); }
        return -1;
    }
    if (pid == 0) {
        if (line) {
            int nul = open(DEVNULL, O_WRONLY);
            dup2(fd[1], 1);
            if (nul >= 0) dup2(nul, 2);
            close(fd[0]);
            close(fd[1]);
        } else if (to_stderr) dup2(2, 1);
        execvp(argv[0], (char *const *)argv);
        _exit(127);
    }
    if (line) {
        close(fd[1]);
        FILE *f = fdopen(fd[0], "r");
        if (f) {
            char buf[256];
            if (fgets(line, (int)n, f)) line[strcspn(line, "\r\n")] = '\0';
            while (fread(buf, 1, sizeof buf, f) > 0) {}
            fclose(f);
        } else close(fd[0]);
    }
    while (waitpid(pid, &st, 0) < 0)
        if (errno != EINTR) return -1;
    if (!WIFEXITED(st)) return -1;
    return WEXITSTATUS(st) == 127 ? -1 : WEXITSTATUS(st);
}
#endif

/* The first line a program prints (a version). */
static void first_line(const char *const argv[], char *out, size_t n)
{
    if (run_argv(argv, 0, out, n) < 0) out[0] = '\0';
}

static void set_home(const char *sdk)
{
#ifdef _WIN32
    _putenv_s("OPENSNES_HOME", sdk);
#else
    setenv("OPENSNES_HOME", sdk, 1);
#endif
}

/* make -C <proj> [target]; the exit code of make, as one of ours. */
static int run_make(cli_ctx *ctx, const char *sdk, const char *proj, const char *target)
{
    char dir[PATHN];
    set_home(sdk);
    make_path(proj, dir, sizeof dir);
    const char *argv[] = {"make", "--no-print-directory", "-C", dir, target, NULL};
    /* --json: our object is the only thing on stdout, make talks on stderr */
    int rc = run_argv(argv, ctx->json, NULL, 0);
    if (rc == -1) { cli_error(ctx, NULL, "cannot run make — is it installed and on the PATH?"); return CLI_IO; }
    return rc == 0 ? CLI_OK : CLI_REFUSED;
}

/* ================================================================== init */

static int write_text(cli_ctx *ctx, const char *path, const char *text)
{
    return cli_write_file(ctx, path, text, strlen(text));
}

/* The game template is the SDK's starter/ project, the one copy kept up to
 * date (it ships in the zip and release-smoke builds it): its main.c, its
 * sprite and the settings file beside it, its .gitignore and its two luna
 * tests, whose ROM is renamed after the project. The Makefile is written by
 * init, with the project's own name and the SDK's path. */
static const char *const STARTER_FILES[] = {
    "main.c", "res/player.png", "res/player.png.toml", ".gitignore", "test/boot.toml", "test/walk_right.toml",
};

static int make_dirs(const char *path);

static int copy_starter(cli_ctx *ctx, const char *sdk, const char *name, const char *leaf)
{
    char src[PATHN], dst[PATHN];
    snprintf(dst, sizeof dst, "%s/test", name);
    if (!make_dirs(dst)) return CLI_IO;
    for (size_t i = 0; i < sizeof STARTER_FILES / sizeof *STARTER_FILES; i++) {
        snprintf(src, sizeof src, "%s/starter/%s", sdk, STARTER_FILES[i]);
        snprintf(dst, sizeof dst, "%s/%s", name, STARTER_FILES[i]);
        size_t len;
        unsigned char *data = cli_read_file(ctx, src, &len);
        if (!data) return CLI_IO;
        int rc;
        if (strncmp(STARTER_FILES[i], "test/", 5) == 0) {
            /* rom = "../game.sfc" -> the project's ROM */
            char *text = malloc(len + 1), *at;
            if (!text) { free(data); return CLI_IO; }
            memcpy(text, data, len); text[len] = '\0';
            if ((at = strstr(text, "../game.sfc")) != NULL) {
                char out[8192];
                *at = '\0';
                snprintf(out, sizeof out, "%s../%s.sfc%s", text, leaf, at + strlen("../game.sfc"));
                rc = write_text(ctx, dst, out);
            } else rc = cli_write_file(ctx, dst, data, len);
            free(text);
        } else rc = cli_write_file(ctx, dst, data, len);
        free(data);
        if (rc != CLI_OK) return rc;
    }
    return CLI_OK;
}

/* mkdir -p */
static int make_dirs(const char *path)
{
    char p[PATHN];
    snprintf(p, sizeof p, "%s", path);
    slashes(p);
    for (char *s = p + 1; *s; s++)
        if (*s == '/') { *s = '\0'; if (*p && !is_dir(p)) os_mkdir(p); *s = '/'; }
    if (!is_dir(p)) os_mkdir(p);
    return is_dir(p);
}

static const cli_opt init_opts[] = {
    { "template", 0, CLI_STR, "NAME", "blank (a text screen) or game (the SDK's starter: a sprite you steer, its settings file, two luna tests)", "blank" },
};

static int run_init(cli_ctx *ctx)
{
    if (ctx->nargs != 1) { cli_error(ctx, NULL, "init takes one name: `opensnes init my-game --template game`"); return CLI_USAGE; }
    const char *name = ctx->args[0], *tpl = cli_str(ctx, "template", "blank");
    const char *modules;
    if (strcmp(tpl, "blank") == 0) modules = "console dma text background";
    else if (strcmp(tpl, "game") == 0) modules = "console dma sprite input";
    else { cli_error(ctx, NULL, "unknown template '%s' — blank or game", tpl); return CLI_REFUSED; }

    char sdk[PATHN];
    if (!require_sdk(ctx, sdk, sizeof sdk)) return CLI_REFUSED;
    struct stat st;
    if (stat(name, &st) == 0) { cli_error(ctx, name, "already exists — init makes a new folder"); return CLI_REFUSED; }

    char p[PATHN], leaf[256], rom_name[32];
    snprintf(leaf, sizeof leaf, "%s", leaf_of(name));
    size_t ll = strlen(leaf);
    while (ll && (leaf[ll - 1] == '/' || leaf[ll - 1] == '\\')) leaf[--ll] = '\0';
    /* the leaf names the ROM and a make target: make cannot hold a space */
    for (const char *c = leaf; *c; c++)
        if (!isalnum((unsigned char)*c) && *c != '_' && *c != '-' && *c != '.') {
            cli_error(ctx, name, "'%c' in the project's name — letters, digits, - _ . only (it names the ROM, and make cannot hold a space)", *c);
            return CLI_REFUSED;
        }
    if (!ll) { cli_error(ctx, name, "no name"); return CLI_REFUSED; }
    snprintf(p, sizeof p, "%s/res", name);
    if (!make_dirs(p)) { cli_error(ctx, name, "cannot create the folder"); return CLI_IO; }

    int rc;
    snprintf(p, sizeof p, "%s/main.c", name);
    if (strcmp(tpl, "blank") == 0) rc = write_text(ctx, p, TEMPLATE_BLANK_MAIN);
    else rc = copy_starter(ctx, sdk, name, leaf);
    if (rc != CLI_OK) return rc;

    /* the header's title: 21 characters, upper case, _ and - as spaces */
    size_t k;
    for (k = 0; k < 21; k++) {
        char c = k < ll ? leaf[k] : ' ';
        rom_name[k] = (c == '_' || c == '-') ? ' ' : (char)toupper((unsigned char)c);
    }
    rom_name[21] = '\0';
    char mk[PATHN * 2], sdk_make[PATHN];
    make_path(sdk, sdk_make, sizeof sdk_make);
    snprintf(mk, sizeof mk,
        "# OpenSNES project: %s\n# Generated by: opensnes init\n\nOPENSNES := %s\n\nTARGET   := %s.sfc\nROM_NAME := %s\n\n"
        "CSRC     := main.c\n\nUSE_LIB     := 1\nLIB_MODULES := %s\n\ninclude $(OPENSNES)/make/common.mk\n",
        leaf, sdk_make, leaf, rom_name, modules);
    snprintf(p, sizeof p, "%s/Makefile", name);
    if ((rc = write_text(ctx, p, mk)) != CLI_OK) return rc;

    if (ctx->json) {
        cli_json_begin(ctx); cli_json_str(ctx, "project", name); cli_json_str(ctx, "template", tpl);
        cli_json_str(ctx, "sdk", sdk); cli_json_str(ctx, "rom", leaf); cli_json_end(ctx);
    } else if (!ctx->quiet) {
        printf("Created project: %s/\n  Template:  %s\n  SDK:       %s\n\nNext steps:\n  cd %s\n  opensnes build\n  opensnes run\n", name, tpl, sdk, name);
    }
    return CLI_OK;
}

/* ================================================ build, clean, test, run */

static const cli_opt build_opts[] = {
    { "clean", 0, CLI_FLAG, NULL, "clean first: a full rebuild", NULL },
};

static int run_build(cli_ctx *ctx)
{
    char sdk[PATHN], proj[PATHN];
    if (!require_sdk(ctx, sdk, sizeof sdk) || !require_project(ctx, proj, sizeof proj)) return CLI_REFUSED;
    int rc = CLI_OK;
    if (cli_has(ctx, "clean")) rc = run_make(ctx, sdk, proj, "clean");
    return rc == CLI_OK ? run_make(ctx, sdk, proj, NULL) : rc;
}

static int run_clean(cli_ctx *ctx)
{
    char sdk[PATHN], proj[PATHN];
    if (!require_sdk(ctx, sdk, sizeof sdk) || !require_project(ctx, proj, sizeof proj)) return CLI_REFUSED;
    return run_make(ctx, sdk, proj, "clean");
}

static const cli_opt test_opts[] = {
    { "update", 0, CLI_FLAG, NULL, "rewrite the visual baselines (asserts.fbhash) of test/*.toml instead of judging", NULL },
};

static int run_test(cli_ctx *ctx)
{
    char sdk[PATHN], proj[PATHN];
    if (!require_sdk(ctx, sdk, sizeof sdk) || !require_project(ctx, proj, sizeof proj)) return CLI_REFUSED;
    return run_make(ctx, sdk, proj, cli_has(ctx, "update") ? "test-update" : "test");
}

static const char *const EMULATORS[] = { "luna-gui", "mesen", "Mesen", "Mesen2", "bsnes", "bsnes-hd", "snes9x", "snes9x-gtk" };

/* The emulator `run` opens: the one asked for, the luna GUI the installer
 * put in the SDK, then the first known one on the PATH. */
static int find_emulator(const char *sdk, const char *preferred, char *out, size_t n)
{
    if (preferred) return which(preferred, out, n);
    char p[PATHN];
    snprintf(p, sizeof p, "%s/testing/bin/luna-gui", sdk);
    if (is_exe(p, out, n)) return 1;
    for (size_t i = 0; i < sizeof EMULATORS / sizeof EMULATORS[0]; i++)
        if (which(EMULATORS[i], out, n)) return 1;
    return 0;
}

static int find_luna(const char *sdk, char *out, size_t n)
{
    const char *env = getenv("LUNA_BIN");
    if (env && *env && is_exe(env, out, n)) return 1;
    char p[PATHN];
    snprintf(p, sizeof p, "%s/testing/bin/luna", sdk);
    if (is_exe(p, out, n)) return 1;
    return which("luna", out, n);
}

/* The ROM the project builds: TARGET of its Makefile. */
static int project_rom(const char *proj, char *out, size_t n)
{
    char p[PATHN], line[1024];
    snprintf(p, sizeof p, "%s/Makefile", proj);
    FILE *f = fopen(p, "r");
    if (!f) return 0;
    int found = 0;
    while (!found && fgets(line, sizeof line, f)) {
        char *s = line;
        while (*s == ' ') s++;
        if (strncmp(s, "TARGET", 6) != 0) continue;
        s += 6;
        while (*s == ' ' || *s == '\t') s++;
        if (*s == ':' || *s == '?') s++;
        if (*s != '=') continue;
        s++;
        while (*s == ' ' || *s == '\t') s++;
        s[strcspn(s, " \t\r\n#")] = '\0';
        if (*s) { snprintf(out, n, "%s/%s", proj, s); found = 1; }
    }
    fclose(f);
    return found && is_file(out);
}

static const cli_opt run_opts[] = {
    { "emulator", 0, CLI_STR, "NAME", "the emulator to open the ROM with (a name on the PATH, or a path)", "luna-gui, then mesen, bsnes, snes9x" },
};

static int run_run(cli_ctx *ctx)
{
    char sdk[PATHN], proj[PATHN], rom[PATHN], emu[PATHN];
    if (!require_sdk(ctx, sdk, sizeof sdk) || !require_project(ctx, proj, sizeof proj)) return CLI_REFUSED;
    int rc = run_make(ctx, sdk, proj, NULL);
    if (rc != CLI_OK) return rc;
    if (!project_rom(proj, rom, sizeof rom)) { cli_error(ctx, proj, "no ROM after the build — TARGET of the Makefile names a .sfc that is not there"); return CLI_REFUSED; }
    const char *asked = cli_has(ctx, "emulator") ? cli_str(ctx, "emulator", NULL) : NULL;
    if (!find_emulator(sdk, asked, emu, sizeof emu)) {
        if (asked) { cli_error(ctx, NULL, "emulator not found: %s", asked); return CLI_REFUSED; }
        printf("Built: %s\nNo emulator found. Run scripts/install-luna.sh (luna-gui), or install Mesen, bsnes or snes9x.\nOpen manually: %s\n", leaf_of(rom), rom);
        return CLI_OK;
    }
    printf("Launching: %s %s\n", leaf_of(emu), leaf_of(rom));
    fflush(stdout);
#ifdef _WIN32
    if (_spawnl(_P_NOWAIT, emu, emu, rom, NULL) == -1) { cli_error(ctx, emu, "cannot start"); return CLI_IO; }
#else
    pid_t pid = fork();
    if (pid < 0) { cli_error(ctx, emu, "cannot start"); return CLI_IO; }
    if (pid == 0) {
        if (!freopen(DEVNULL, "w", stdout) || !freopen(DEVNULL, "w", stderr)) _exit(127);
        setsid();
        execl(emu, emu, rom, (char *)NULL);
        _exit(127);
    }
#endif
    return CLI_OK;
}

/* ======================================================= budget, release */

/* <sdk>/bin/<tool> <sub> [<opt>] <file>; the tool's exit code as one of ours. */
static int run_tool(cli_ctx *ctx, const char *sdk, const char *tool, const char *sub, const char *opt, const char *file, int to_stderr)
{
    char exe[PATHN], found[PATHN];
    snprintf(exe, sizeof exe, "%s/bin/%s", sdk, tool);
    if (!is_exe(exe, found, sizeof found)) { cli_error(ctx, exe, "not found — the SDK is not built (`opensnes doctor`)"); return CLI_IO; }
    const char *argv[] = {found, sub, opt ? opt : file, opt ? file : NULL, NULL};
    int rc = run_argv(argv, to_stderr, NULL, 0);
    if (rc == -1) { cli_error(ctx, found, "cannot start"); return CLI_IO; }
    return rc == 0 ? CLI_OK : CLI_REFUSED;
}

/* A path under the current folder, said without it: reports stay readable. */
static const char *shown(const char *path)
{
    static char cwd[PATHN];
    if (!os_getcwd(cwd, sizeof cwd)) return path;
    slashes(cwd);
    size_t l = strlen(cwd);
    return (l && strncmp(path, cwd, l) == 0 && path[l] == '/' && path[l + 1]) ? path + l + 1 : path;
}

static const cli_opt budget_opts[] = {
    { "frame", 0, CLI_FLAG, NULL, "also measure the cost of a frame: the busy share of the CPU, the worst frame, the frames that lagged (runs the ROM in luna)", NULL },
    { "frames", 0, CLI_INT, "N", "frames measured with --frame, after the warm-up", "300" },
    { "from-frame", 0, CLI_INT, "F", "the frame the measure starts at (the warm-up before it is not counted)", "20" },
    { "input", 0, CLI_STR, "SCRIPT", "scripted joypad-1 input for the run (luna's `--input` grammar), to reach the scene to measure", NULL },
    { "top", 0, CLI_INT, "N", "also list the N functions that cost the most in the measured frames", "0" },
};

/* The number after "key": in s (a JSON object, from luna), or -1. */
static long json_num(const char *s, const char *key)
{
    char pat[64];
    snprintf(pat, sizeof pat, "\"%s\"", key);
    const char *p = strstr(s, pat);
    if (!p) return -1;
    p += strlen(pat);
    while (*p == ' ' || *p == ':') p++;
    if (*p < '0' || *p > '9') return -1;
    return strtol(p, NULL, 10);
}

/* `budget --frame`: luna profiles the ROM from frame 20 and its frame_summary says what the CPU
 * spent: the busy master cycles of the mean and of the worst frame (CPU, DMA, HDMA and refresh),
 * against the whole frame; the frames that lagged. The ROM's own idle loop is not counted. */
static int budget_frame(cli_ctx *ctx, const char *sdk, const char *rom)
{
    char luna[PATHN], out[PATHN], junk[256], from[16], until[16];
    int n = cli_int(ctx, "frames", 300), f0 = cli_int(ctx, "from-frame", 20), top = cli_int(ctx, "top", 0);
    const char *input = cli_has(ctx, "input") ? cli_str(ctx, "input", NULL) : NULL;
    if (n < 10 || n > 36000) { cli_error(ctx, NULL, "--frames takes 10 to 36000"); return CLI_USAGE; }
    if (f0 < 0 || f0 > 1000000) { cli_error(ctx, NULL, "--from-frame takes 0 to 1000000"); return CLI_USAGE; }
    if (top < 0 || top > 50) { cli_error(ctx, NULL, "--top takes 0 to 50"); return CLI_USAGE; }
    if (!find_luna(sdk, luna, sizeof luna)) { cli_error(ctx, NULL, "luna not found — scripts/install-luna.sh fetches it (`opensnes doctor`)"); return CLI_IO; }
    snprintf(out, sizeof out, "%s.frame.json", rom);
    snprintf(from, sizeof from, "%d", f0);
    snprintf(until, sizeof until, "%d", f0 + n);
    const char *argv[12] = {luna, "profile", rom, "--from-frame", from, "--until-frame", until, "--out", out, NULL};
    if (input) { argv[9] = "--input"; argv[10] = input; argv[11] = NULL; }
    int rc = run_argv(argv, 0, junk, sizeof junk);
    size_t len = 0;
    unsigned char *data = rc == 0 ? cli_read_file(ctx, out, &len) : NULL;
    remove(out);
    if (!data) { cli_error(ctx, rom, "luna could not profile the ROM (run `luna profile` by hand to see why)"); return CLI_IO; }
    char *txt = (char *)malloc(len + 1);
    if (!txt) { free(data); return CLI_IO; }
    memcpy(txt, data, len);
    txt[len] = '\0';
    free(data);
    const char *sum = strstr(txt, "\"frame_summary\"");
    long mean = sum ? json_num(sum, "active_mean") : -1, worst = sum ? json_num(sum, "active_max") : -1;
    long wframe = sum ? json_num(sum, "active_max_frame") : -1, total = sum ? json_num(sum, "total_mean") : -1;
    long lag = sum ? json_num(sum, "lag_frames") : -1, lagrun = sum ? json_num(sum, "lag_run") : -1;
    /* The functions that cost the most: luna's entries, heaviest first; the wait for the next
     * frame (idle_mclk > 0) is not a function of the game. */
    char tname[10][64];
    long tcost[10];
    int tn = 0;
    if (top > 0) {
        if (top > 10) top = 10;
        const char *end = strstr(txt, "\"frame_series\""), *p = strstr(txt, "\"entries\"");
        while (p && (p = strstr(p + 1, "\"symbol\"")) && (!end || p < end)) {
            const char *nm = p + 8;
            while (*nm == ' ' || *nm == ':') nm++;
            if (*nm == '"') nm++;
            size_t l = strcspn(nm, "\"");
            long c = json_num(p, "mclk"), idle = json_num(p, "idle_mclk");
            if (c <= 0 || idle > 0) continue;
            int at = tn;
            while (at > 0 && tcost[at - 1] < c) at--;
            if (at >= top) continue;
            if (tn < top) tn++;
            for (int k = tn - 1; k > at; k--) { memcpy(tname[k], tname[k - 1], 64); tcost[k] = tcost[k - 1]; }
            snprintf(tname[at], 64, "%.*s", (int)(l < 63 ? l : 63), nm);
            tcost[at] = c;
        }
    }
    free(txt);
    /* What the run wrote to VRAM and CGRAM, from frame 0 (the loading is part of it): luna state
     * --vram-writers, whose totals count distinct words and entries. A luna without the totals
     * (before 1.43) leaves these at -1 and the lines are left out. */
    long vwords = -1, centries = -1;
    {
        char wf[PATHN], sj[PATHN];
        snprintf(wf, sizeof wf, "%s.writers.txt", rom);
        snprintf(sj, sizeof sj, "%s.state.json", rom);
        const char *sargv[14] = {luna, "state", rom, "--until-frame", until, "--vram-writers", wf, "--vram-writers-from", "0", "--out", sj, NULL, NULL, NULL};
        if (input) { sargv[11] = "--input"; sargv[12] = input; }
        if (run_argv(sargv, 0, junk, sizeof junk) == 0) {
            size_t sl = 0;
            unsigned char *sd = cli_read_file(ctx, sj, &sl);
            if (sd) {
                char *st = (char *)malloc(sl + 1);
                if (st) {
                    memcpy(st, sd, sl);
                    st[sl] = '\0';
                    const char *tot = strstr(st, "\"totals\"");
                    if (tot) { vwords = json_num(tot, "vram_words"); centries = json_num(tot, "cgram_entries"); }
                    free(st);
                }
                free(sd);
            }
        }
        remove(wf);
        remove(sj);
    }
    if (mean < 0 || worst < 0 || total <= 0 || lag < 0) { cli_error(ctx, rom, "luna's report has no frame summary (luna too old? `opensnes doctor`)"); return CLI_IO; }
    if (ctx->json) {
        printf("{\"frame\":{\"frames\":%d,\"from_frame\":%d,\"total_mclk\":%ld,\"busy_mean_mclk\":%ld,\"busy_worst_mclk\":%ld,"
               "\"busy_worst_frame\":%ld,\"lag_frames\":%ld,\"lag_longest_run\":%ld,\"vram_words_written\":%ld,\"cgram_entries_written\":%ld}}\n",
               n, f0, total, mean, worst, wframe, lag, lagrun < 0 ? 0 : lagrun, vwords, centries);
        return CLI_OK;
    }
    printf("Frame (luna profile, %d frames from frame %d; one frame is %ld master cycles)\n", n, f0, total);
    printf("  busy, mean          %7ld / %ld   %3ld%%\n", mean, total, (mean * 100 + total / 2) / total);
    printf("  busy, worst frame   %7ld / %ld   %3ld%%   (frame %ld)\n", worst, total, (worst * 100 + total / 2) / total, wframe);
    printf("  frames that lagged  %ld of %d%s\n", lag, n, lag ? "   <- the game missed a VBlank" : "");
    if (vwords >= 0 && centries >= 0) {
        printf("  VRAM written        %7ld words (%ld bytes)   %3ld%% of 32 K words   (frames 0 to %d, loading included)\n",
               vwords, vwords * 2, (vwords * 100 + 16384) / 32768, f0 + n);
        printf("  CGRAM written       %7ld colours   %3ld%% of 256\n", centries, (centries * 100 + 128) / 256);
    }
    for (int k = 0; k < tn; k++)
        printf("  #%d %-34s %9ld master cycles over %d frames (%ld a frame)\n", k + 1, tname[k], tcost[k], n, tcost[k] / n);
    printf("  (busy = CPU, DMA, HDMA and DRAM refresh; the wait for the next frame is not counted)\n");
    return CLI_OK;
}

static int run_budget(cli_ctx *ctx)
{
    char sdk[PATHN], proj[PATHN], rom[PATHN];
    if (!require_sdk(ctx, sdk, sizeof sdk) || !require_project(ctx, proj, sizeof proj)) return CLI_REFUSED;
    /* the build talks on stderr: stdout is the report alone */
    cli_ctx quiet = *ctx;
    quiet.json = 1;
    int rc = run_make(&quiet, sdk, proj, NULL);
    if (rc != CLI_OK) return rc;
    if (!project_rom(proj, rom, sizeof rom)) { cli_error(ctx, proj, "no ROM after the build — TARGET of the Makefile names a .sfc that is not there"); return CLI_REFUSED; }
    rc = run_tool(ctx, sdk, "opensnes-rom", "budget", ctx->json ? "--json" : NULL, shown(rom), 0);
    if (rc != CLI_OK || !cli_has(ctx, "frame")) return rc;
    if (!ctx->json) printf("\n");
    return budget_frame(ctx, sdk, rom);
}

/* Does the project declare tests (test/<name>.toml)? */
static int has_tests(const char *proj)
{
    char p[PATHN];
    int found = 0;
#ifdef _WIN32
    struct _finddata_t fd;
    snprintf(p, sizeof p, "%s/test/*.toml", proj);
    intptr_t h = _findfirst(p, &fd);
    if (h != -1) { found = 1; _findclose(h); }
#else
    snprintf(p, sizeof p, "%s/test", proj);
    DIR *d = opendir(p);
    if (!d) return 0;
    for (struct dirent *e; !found && (e = readdir(d));) {
        size_t l = strlen(e->d_name);
        found = l > 5 && strcmp(e->d_name + l - 5, ".toml") == 0;
    }
    closedir(d);
#endif
    return found;
}

static const cli_opt release_opts[] = {
    { "out", 'o', CLI_STR, "DIR", "write the ROM in DIR", "release/ in the project" },
    { "tag", 0, CLI_STR, "TAG", "name the file <rom>-TAG.sfc (a version, a date, a build number)", NULL },
    { "no-test", 0, CLI_FLAG, NULL, "do not run the project's tests", NULL },
};

static int run_release(cli_ctx *ctx)
{
    char sdk[PATHN], proj[PATHN], rom[PATHN], out_dir[PATHN], out[PATHN * 2 + 64], stem[256];
    if (!require_sdk(ctx, sdk, sizeof sdk) || !require_project(ctx, proj, sizeof proj)) return CLI_REFUSED;
    const char *tag = cli_has(ctx, "tag") ? cli_str(ctx, "tag", "") : NULL;
    if (tag)
        for (const char *c = tag; *c; c++)
            if (!isalnum((unsigned char)*c) && *c != '.' && *c != '-' && *c != '_') {
                cli_error(ctx, NULL, "'%c' in --tag — letters, digits, . - _ only (it goes in a file name)", *c);
                return CLI_USAGE;
            }

    /* from nothing: a release is never an incremental build */
    cli_ctx quiet = *ctx;
    quiet.json = 1;
    int rc = run_make(&quiet, sdk, proj, "clean");
    if (rc == CLI_OK) rc = run_make(&quiet, sdk, proj, NULL);
    if (rc != CLI_OK) { cli_error(ctx, proj, "the build failed — nothing released"); return rc; }
    if (!project_rom(proj, rom, sizeof rom)) { cli_error(ctx, proj, "no ROM after the build — TARGET of the Makefile names a .sfc that is not there"); return CLI_REFUSED; }

    const char *tests;
    if (cli_has(ctx, "no-test")) tests = "skipped";
    else if (!has_tests(proj)) {
        tests = "none";
        cli_warn(ctx, proj, "no test/*.toml: this ROM is released without having run (docs/GETTING_STARTED.md, 'Test your game')");
    } else {
        if (run_make(&quiet, sdk, proj, "test") != CLI_OK) { cli_error(ctx, proj, "the tests failed — nothing released"); return CLI_REFUSED; }
        tests = "passed";
    }

    /* the header and the checksum, on the ROM as built */
    if ((rc = run_tool(ctx, sdk, "opensnes-rom", "inspect", "-q", rom, 1)) != CLI_OK) {
        cli_error(ctx, rom, "refused by opensnes-rom inspect — nothing released");
        return rc;
    }

    if (cli_has(ctx, "out")) snprintf(out_dir, sizeof out_dir, "%s", cli_str(ctx, "out", ""));
    else snprintf(out_dir, sizeof out_dir, "%s/release", proj);
    if (!make_dirs(out_dir)) { cli_error(ctx, out_dir, "cannot create the folder"); return CLI_IO; }
    cli_stem(rom, stem, sizeof stem);
    snprintf(out, sizeof out, "%s/%s%s%s.sfc", out_dir, stem, tag ? "-" : "", tag ? tag : "");
    size_t len;
    unsigned char *data = cli_read_file(ctx, rom, &len);
    if (!data) return CLI_IO;
    rc = cli_write_file(ctx, out, data, len);
    free(data);
    if (rc != CLI_OK) return rc;

    if (ctx->json) {
        cli_json_begin(ctx); cli_json_str(ctx, "rom", shown(out)); cli_json_int(ctx, "bytes", (long)len);
        cli_json_str(ctx, "tests", tests); cli_json_end(ctx);
        return CLI_OK;
    }
    if (!ctx->quiet) printf("Released: %s (tests: %s)\n", shown(out), tests);
    return ctx->quiet ? CLI_OK : run_tool(ctx, sdk, "opensnes-rom", "inspect", NULL, shown(out), 0);
}

/* ================================================================ doctor */

/* What a project's build may call (make/common.mk), by need. */
static const char *const REQUIRED_BINS[] = { "cc65816", "cproc-qbe", "qbe", "wla-65816", "wlalink", "opensnes-rom" };
static const char *const ASSET_BINS[] = {
    "opensnes-sprite", "opensnes-tileset", "opensnes-level", "opensnes-text", "opensnes-palette", "opensnes-image",
    "opensnes-sample", "opensnes-music", "opensnes-save", "opensnes-tilering", "opensnes-apustream", "wla-spc700", "wla-superfx", "sa1_patch",
};

typedef struct { cli_ctx *ctx; int fails, warns; } doctor;

static void report(doctor *d, const char *status, const char *name, const char *detail)
{
    if (!strcmp(status, "fail")) d->fails++;
    if (!strcmp(status, "warn")) d->warns++;
    if (d->ctx->json) {
        cli_json_object(d->ctx, NULL); cli_json_str(d->ctx, "check", name); cli_json_str(d->ctx, "status", status);
        cli_json_str(d->ctx, "detail", detail); cli_json_close(d->ctx);
    } else {
        printf("  %s: %s%s%s\n", !strcmp(status, "ok") ? "OK" : !strcmp(status, "warn") ? "WARN" : "FAIL", name, *detail ? " — " : "", detail);
    }
}

static int count_objects(const char *dir)
{
    int n = 0;
#ifdef _WIN32
    char pat[PATHN];
    struct _finddata_t fd;
    snprintf(pat, sizeof pat, "%s/*.o", dir);
    intptr_t h = _findfirst(pat, &fd);
    if (h == -1) return 0;
    do n++; while (_findnext(h, &fd) == 0);
    _findclose(h);
#else
    DIR *d = opendir(dir);
    if (!d) return 0;
    for (struct dirent *e; (e = readdir(d));) {
        size_t l = strlen(e->d_name);
        if (l > 2 && strcmp(e->d_name + l - 2, ".o") == 0) n++;
    }
    closedir(d);
#endif
    return n;
}

static int run_doctor(cli_ctx *ctx)
{
    doctor d = { ctx, 0, 0 };
    char sdk[PATHN], p[PATHN], found[PATHN], line[512], detail[PATHN + 600];
    int have_sdk = find_sdk(sdk, sizeof sdk);
    if (ctx->json) { cli_json_begin(ctx); cli_json_array(ctx, "checks"); }
    else printf("OpenSNES Doctor\n========================================\n");
    if (!have_sdk) {
        report(&d, "fail", "SDK", "not found: set OPENSNES_HOME, or run the opensnes of the SDK's bin/");
    } else {
        report(&d, "ok", "SDK", sdk);
        /* cc65816 preprocesses with the host's cc (or clang, or gcc) before cproc */
        if (which("cc", found, sizeof found)) { { const char *v[] = {"cc", "--version", NULL}; first_line(v, line, sizeof line); } report(&d, "ok", "host cc", line); }
        else if (which("clang", found, sizeof found)) { { const char *v[] = {"clang", "--version", NULL}; first_line(v, line, sizeof line); } report(&d, "ok", "host cc", line); }
        else if (which("gcc", found, sizeof found)) { { const char *v[] = {"gcc", "--version", NULL}; first_line(v, line, sizeof line); } report(&d, "ok", "host cc", line); }
        else report(&d, "fail", "host cc", "no cc, clang or gcc on the PATH; cc65816 needs one for the preprocessing stage");
        if (which("make", found, sizeof found)) report(&d, "ok", "make", found);
        else report(&d, "fail", "make", "not found on the PATH; the build is make/common.mk");
        int missing = 0;
        for (size_t i = 0; i < sizeof REQUIRED_BINS / sizeof REQUIRED_BINS[0]; i++) {
            snprintf(p, sizeof p, "%s/bin/%s", sdk, REQUIRED_BINS[i]);
            if (!is_exe(p, NULL, 0)) { snprintf(detail, sizeof detail, "not in %s/bin — every build needs it", sdk); report(&d, "fail", REQUIRED_BINS[i], detail); missing++; }
        }
        if (!missing) report(&d, "ok", "compiler, assembler, linker, opensnes-rom", "");
        missing = 0;
        for (size_t i = 0; i < sizeof ASSET_BINS / sizeof ASSET_BINS[0]; i++) {
            snprintf(p, sizeof p, "%s/bin/%s", sdk, ASSET_BINS[i]);
            if (!is_exe(p, NULL, 0)) { snprintf(detail, sizeof detail, "not in %s/bin — a project that uses it will not build", sdk); report(&d, "warn", ASSET_BINS[i], detail); missing++; }
        }
        if (!missing) report(&d, "ok", "asset and chip tools", "");
        if (which("clang", found, sizeof found)) report(&d, "ok", "clang", "the C lint pre-pass of every build");
        else report(&d, "warn", "clang", "not found — no C lint pre-pass (optional)");
        snprintf(p, sizeof p, "%s/lib/build/lorom", sdk);
        int objs = count_objects(p);
        if (objs) { snprintf(detail, sizeof detail, "%d objects (lorom)", objs); report(&d, "ok", "library", detail); }
        else report(&d, "fail", "library", "not built — the release zip ships it; in the repository, `make lib`");
        if (find_luna(sdk, found, sizeof found)) {
            const char *v[] = {found, "--version", NULL};
            first_line(v, line, sizeof line);
            snprintf(detail, sizeof detail, "%s (%s)", found, line);
            report(&d, "ok", "luna", detail);
        } else report(&d, "warn", "luna", "not found — scripts/install-luna.sh fetches it (`opensnes test` and the debugger need it)");
        if (find_emulator(sdk, NULL, found, sizeof found)) report(&d, "ok", "emulator", leaf_of(found));
        else report(&d, "warn", "emulator", "none found for `opensnes run` — luna-gui (scripts/install-luna.sh), Mesen, bsnes or snes9x");
        char proj[PATHN];
        if (walk_up(is_project, proj, sizeof proj)) report(&d, "ok", "project", proj);
        else if (!ctx->json) printf("  (no project in the current directory)\n");
    }
    if (ctx->json) { cli_json_close(ctx); cli_json_int(ctx, "failures", d.fails); cli_json_int(ctx, "warnings", d.warns); cli_json_end(ctx); }
    return d.fails ? CLI_REFUSED : CLI_OK;
}

/* =============================================================== upgrade */

#define MAX_NAMES 256
static struct { char name[64]; char what[320]; } names[MAX_NAMES];
static int nnames;

static int load_names(cli_ctx *ctx, const char *path, int changed)
{
    FILE *f = fopen(path, "r");
    if (!f) { cli_error(ctx, path, "the name list is missing from the SDK"); return 0; }
    char line[1024];
    while (fgets(line, sizeof line, f)) {
        line[strcspn(line, "\r\n")] = '\0';
        if (!*line || *line == '#' || nnames >= MAX_NAMES) continue;
        char *what = strchr(line, '\t'), *header = NULL;
        if (!what) continue;
        *what++ = '\0';
        if ((header = strchr(what, '\t'))) *header++ = '\0';
        snprintf(names[nnames].name, sizeof names[0].name, "%s", line);
        if (changed) snprintf(names[nnames].what, sizeof names[0].what, "changes meaning: %s", what);
        else snprintf(names[nnames].what, sizeof names[0].what, "removed: use %s (removed from %s)", what, header ? header : "");
        nnames++;
    }
    fclose(f);
    return 1;
}

static int is_word(int c) { return isalnum(c) || c == '_'; }

static int scan_file(const char *path)
{
    FILE *f = fopen(path, "rb");
    if (!f) return 0;
    int hits = 0, lineno = 0;
    size_t cap = 4096, len;
    char *line = malloc(cap);
    while (line && fgets(line, (int)cap, f)) {
        len = strlen(line);
        while (len == cap - 1 && line[len - 1] != '\n') {       /* a long line: grow */
            char *g = realloc(line, cap * 2);
            if (!g) break;
            line = g;
            if (!fgets(line + len, (int)cap + 1, f)) break;
            cap *= 2; len = strlen(line);
        }
        lineno++;
        char *cut = strstr(line, "//");
        if (cut) *cut = '\0';
        for (char *p = line; *p;) {
            if (!is_word((unsigned char)*p)) { p++; continue; }
            char *e = p;
            while (is_word((unsigned char)*e)) e++;
            size_t wl = (size_t)(e - p);
            for (int k = 0; k < nnames; k++)
                if (strlen(names[k].name) == wl && strncmp(names[k].name, p, wl) == 0) {
                    printf("%s:%d: %s \xe2\x80\x94 %s\n", path, lineno, names[k].name, names[k].what);
                    hits++;
                    break;
                }
            p = e;
        }
    }
    free(line);
    fclose(f);
    return hits;
}

static char **files;
static int nfiles, capfiles;

static void add_file(const char *p)
{
    if (nfiles == capfiles) {
        int cap = capfiles ? capfiles * 2 : 256;
        char **grown = realloc(files, (size_t)cap * sizeof *files);
        if (!grown) return;                 /* out of memory: the list stays as it is */
        files = grown; capfiles = cap;
    }
    files[nfiles] = malloc(strlen(p) + 1);
    if (files[nfiles]) strcpy(files[nfiles++], p);
}

static int source_suffix(const char *name)
{
    const char *dot = strrchr(name, '.');
    return dot && (!strcmp(dot, ".c") || !strcmp(dot, ".h") || !strcmp(dot, ".asm") || !strcmp(dot, ".s") || !strcmp(dot, ".inc"));
}

static void collect(const char *dir)
{
    char p[PATHN];
#ifdef _WIN32
    struct _finddata_t fd;
    snprintf(p, sizeof p, "%s/*", dir);
    intptr_t h = _findfirst(p, &fd);
    if (h == -1) return;
    do {
        if (!strcmp(fd.name, ".") || !strcmp(fd.name, "..")) continue;
        snprintf(p, sizeof p, "%s/%s", dir, fd.name);
        if (fd.attrib & _A_SUBDIR) collect(p);
        else if (source_suffix(fd.name)) add_file(p);
    } while (_findnext(h, &fd) == 0);
    _findclose(h);
#else
    DIR *d = opendir(dir);
    if (!d) return;
    for (struct dirent *e; (e = readdir(d));) {
        if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, "..")) continue;
        snprintf(p, sizeof p, "%s/%s", dir, e->d_name);
        if (is_dir(p)) collect(p);
        else if (source_suffix(e->d_name) && is_file(p)) add_file(p);
    }
    closedir(d);
#endif
}

static int by_name(const void *a, const void *b) { return strcmp(*(char *const *)a, *(char *const *)b); }

static const cli_opt upgrade_opts[] = {
    { "removed-only", 0, CLI_FLAG, NULL, "leave out the calls that kept their name and changed meaning (they are current API)", NULL },
};

static int run_upgrade(cli_ctx *ctx)
{
    char sdk[PATHN], p[PATHN], headers[PATHN];
    if (!require_sdk(ctx, sdk, sizeof sdk)) return CLI_REFUSED;
    nnames = 0;
    snprintf(p, sizeof p, "%s/make/removed_api.txt", sdk);
    if (!load_names(ctx, p, 0)) return CLI_IO;
    snprintf(p, sizeof p, "%s/make/changed_api.txt", sdk);
    if (!cli_has(ctx, "removed-only") && !load_names(ctx, p, 1)) return CLI_IO;
    snprintf(headers, sizeof headers, "%s/lib/include/snes/", sdk);

    for (int i = 0; i < ctx->nargs; i++) {
        char arg[PATHN];
        snprintf(arg, sizeof arg, "%s", ctx->args[i]);
        size_t l = strlen(arg);
        while (l > 1 && (arg[l - 1] == '/' || arg[l - 1] == '\\')) arg[--l] = '\0';
        if (is_file(arg)) add_file(arg);
        else if (is_dir(arg)) {
            int from = nfiles;
            collect(arg);
            if (files && nfiles > from) qsort(files + from, (size_t)(nfiles - from), sizeof *files, by_name);
        } else { cli_error(ctx, arg, "no such file or folder"); return CLI_REFUSED; }
    }
    int hits = 0, scanned = 0;
    for (int i = 0; i < nfiles; i++) {
        /* the SDK's own headers name the removed names on purpose */
        char full[PATHN];
        if (abs_path(files[i], full, sizeof full) && strncmp(full, headers, strlen(headers)) == 0) continue;
        hits += scan_file(files[i]);
        scanned++;
    }
    if (!ctx->quiet)
        printf("\nopensnes upgrade: %d hit(s) in %d file(s) (the names of make/removed_api.txt and make/changed_api.txt; docs/UPGRADING.md)\n", hits, scanned);
    return hits ? CLI_REFUSED : CLI_OK;
}

/* ================================================================== main */

static const cli_cmd cmds[] = {
    { "init", "create a project folder: main.c, Makefile, res/ (and two luna tests with --template game)", init_opts, CLI_N(init_opts),
      "init my-game --template game", 1, run_init },
    { "build", "build the project of the current folder (make)", build_opts, CLI_N(build_opts), "build --clean", 0, run_build },
    { "clean", "remove what the build made", NULL, 0, "clean", 0, run_clean },
    { "run", "build, then open the ROM in an emulator", run_opts, CLI_N(run_opts), "run --emulator mesen", 0, run_run },
    { "test", "run the project's tests (test/*.toml) in luna", test_opts, CLI_N(test_opts), "test --update", 0, run_test },
    { "budget", "build, then what the game uses of the console: ROM bank by bank, RAM, the VRAM and CGRAM of its assets; with --frame, the cost of a frame under luna", budget_opts, CLI_N(budget_opts),
      "budget --frame", 0, run_budget },
    { "release", "a clean build, the project's tests, the header and checksum, then the ROM in release/ with its CRC32 and SHA-1",
      release_opts, CLI_N(release_opts), "release --tag v1.0", 0, run_release },
    { "doctor", "check the installation: SDK, host compiler, make, the binaries, the library, luna, an emulator (exit 1 on a failure)", NULL, 0,
      "doctor", 0, run_doctor },
    { "upgrade", "in your sources, the names OpenSNES 0.49 removed and the calls whose meaning changed, with what to use (exit 1 on a hit)",
      upgrade_opts, CLI_N(upgrade_opts), "upgrade src/", 1, run_upgrade },
};

int main(int argc, char **argv)
{
    static const cli_tool tool = {
        "opensnes", TOOL_VERSION, "the project tool of the OpenSNES SDK: create, build, run, test, measure and release a game", cmds, CLI_N(cmds),
    };
    g_argv0 = argc ? argv[0] : NULL;
    return cli_main(&tool, argc, argv);
}
