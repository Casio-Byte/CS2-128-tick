/*
 * tp_files_posix.h - file layer of the tick patch for Linux (CS2 dedicated server).
 *
 * Same rules as the Windows layer (tp_files.h):
 *  - every file must be a known original build (SHA-256) or a file we patched ourselves,
 *    otherwise nothing is changed;
 *  - originals are backed up OUTSIDE the game folder:
 *      $XDG_DATA_HOME/cs2-128-tick/backup/<hash of the install path>/<name>.orig + .meta
 *    (default ~/.local/share/...), with SHA-256, mode and access/modify times;
 *  - restore writes the original bytes back, puts mode and times back, verifies the
 *    SHA-256 and deletes the backup. (Linux has no settable change-time/ctime.)
 *  - files are replaced via <file>.tptmp + rename(), so a running server keeps its
 *    old mapping and never sees a half-written file.
 *
 * Tables: sites_linux.h (tpl_builds). LAN / -insecure use only.
 */
#pragma once
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdarg.h>
#include <errno.h>
#include <fcntl.h>
#include <unistd.h>
#include <sys/stat.h>
#include <sys/types.h>
#include "tickpatch.h"
#include "sites_linux.h"

typedef void (*tpl_log_fn)(const char *fmt, ...);
#define TPL_N 3
#define TPL_PATH 4096
static const char *TPL_REL[TPL_N] = {
    "game/bin/linuxsteamrt64/libengine2.so",
    "game/csgo/bin/linuxsteamrt64/libserver.so",
    "game/csgo/bin/linuxsteamrt64/libclient.so",      /* optional: patched only if present and in the table */
};
static const char *TPL_NAME[TPL_N] = { "libengine2.so", "libserver.so", "libclient.so" };

static char tpl_store_dir[TPL_PATH] = "";
static void tpl_set_store(const char *dir) { snprintf(tpl_store_dir, sizeof tpl_store_dir, "%s", dir); }

static int tpl_exists(const char *p) { struct stat s; return stat(p, &s) == 0 && S_ISREG(s.st_mode); }

static int tpl_mkdirs(const char *path)
{
    char t[TPL_PATH]; snprintf(t, sizeof t, "%s", path);
    for (char *q = t + 1; *q; q++) if (*q == '/') { *q = 0; if (mkdir(t, 0700) && errno != EEXIST) return -1; *q = '/'; }
    return (mkdir(t, 0700) && errno != EEXIST) ? -1 : 0;
}

/* whole file + 1 spare byte (for a terminator) */
static uint8_t *tpl_read(const char *p, size_t *n, int *err)
{
    FILE *f = fopen(p, "rb"); if (!f) { if (err) *err = errno; return NULL; }
    if (fseek(f, 0, SEEK_END)) { if (err) *err = errno; fclose(f); return NULL; }
    long L = ftell(f); rewind(f);
    if (L < 0) { if (err) *err = errno; fclose(f); return NULL; }
    uint8_t *b = (uint8_t *)malloc((size_t)L + 1);
    if (!b) { if (err) *err = ENOMEM; fclose(f); return NULL; }
    if (fread(b, 1, (size_t)L, f) != (size_t)L) { if (err) *err = EIO; free(b); fclose(f); return NULL; }
    fclose(f); b[L] = 0; *n = (size_t)L; return b;
}
static int tpl_write_file(const char *p, const uint8_t *b, size_t n, mode_t mode, int *err)
{
    int fd = open(p, O_WRONLY | O_CREAT | O_TRUNC, mode); if (fd < 0) { if (err) *err = errno; return 0; }
    size_t done = 0;
    while (done < n) { ssize_t w = write(fd, b + done, n - done); if (w <= 0) { if (err) *err = errno; close(fd); unlink(p); return 0; } done += (size_t)w; }
    if (fsync(fd)) { if (err) *err = errno; close(fd); unlink(p); return 0; }
    close(fd); return 1;
}
static int tpl_write_replace(const char *dst, const uint8_t *b, size_t n, mode_t mode, int *err)
{
    char t[TPL_PATH]; snprintf(t, sizeof t, "%s.tptmp", dst);
    if (!tpl_write_file(t, b, n, mode, err)) return 0;
    if (rename(t, dst)) { if (err) *err = errno; unlink(t); return 0; }
    return 1;
}

typedef struct { mode_t mode; struct timespec a, m; uid_t uid; gid_t gid; int ok; } tpl_stamp;
static tpl_stamp tpl_get_stamp(const char *p)
{
    tpl_stamp s; memset(&s, 0, sizeof s); struct stat st;
    if (stat(p, &st) == 0) { s.mode = st.st_mode & 07777; s.a = st.st_atim; s.m = st.st_mtim; s.uid = st.st_uid; s.gid = st.st_gid; s.ok = 1; }
    return s;
}
static void tpl_put_stamp(const char *p, const tpl_stamp *s)
{
    if (!s->ok) return;
    if (chown(p, s->uid, s->gid)) { /* only possible as root or same owner - fine either way */ }
    chmod(p, s->mode);
    struct timespec ts[2] = { s->a, s->m }; utimensat(AT_FDCWD, p, ts, 0);   /* times last: chmod/chown change ctime only */
}

static const tp_dll *tpl_find(int i, const char *sha, const char **build)
{
    for (int b = 0; b < TPL_NBUILDS; b++) {
        const tp_dll *t = tpl_builds[b][i];
        if (t && !strcmp(t->sha256, sha)) { if (build) *build = tpl_build_names[b]; return t; }
    }
    return NULL;
}
/* does any known build patch this file at all? (libclient.so may be absent from a table) */
static int tpl_wanted(int i) { for (int b = 0; b < TPL_NBUILDS; b++) if (tpl_builds[b][i]) return 1; return 0; }

static int tpl_is_cs2(const char *root)
{
    char p[TPL_PATH]; snprintf(p, sizeof p, "%s/%s", root, TPL_REL[0]); return tpl_exists(p);
}

/* ------------------------------------------------------------ backup store */
static void tpl_store_paths(const char *root, int i, char *bak, char *meta, char *dir)
{
    char r[TPL_PATH]; snprintf(r, sizeof r, "%s", root);
    size_t L = strlen(r); while (L > 1 && r[L - 1] == '/') r[--L] = 0;
    uint64_t h = 1469598103934665603ULL; for (size_t k = 0; k < L; k++) { h ^= (uint8_t)r[k]; h *= 1099511628211ULL; }
    char d[TPL_PATH];
    if (tpl_store_dir[0]) snprintf(d, sizeof d, "%s/%016llx", tpl_store_dir, (unsigned long long)h);
    else {
        const char *x = getenv("XDG_DATA_HOME"), *home = getenv("HOME");
        if (x && *x) snprintf(d, sizeof d, "%s/cs2-128-tick/backup/%016llx", x, (unsigned long long)h);
        else snprintf(d, sizeof d, "%s/.local/share/cs2-128-tick/backup/%016llx", home && *home ? home : ".", (unsigned long long)h);
    }
    if (dir) snprintf(dir, TPL_PATH, "%s", d);
    if (bak) snprintf(bak, TPL_PATH, "%s/%s.orig", d, TPL_NAME[i]);
    if (meta) snprintf(meta, TPL_PATH, "%s/%s.meta", d, TPL_NAME[i]);
}

typedef struct { int rate; char patched[65], orig[65]; tpl_stamp st; } tpl_meta;

static int tpl_meta_read(const char *p, tpl_meta *m)
{
    memset(m, 0, sizeof *m);
    size_t n; uint8_t *b = tpl_read(p, &n, NULL); if (!b) return 0;
    char *s = (char *)b, *q; long long v; unsigned long u;
    if ((q = strstr(s, "rate="))) m->rate = atoi(q + 5);
    if ((q = strstr(s, "patched=")) && strlen(q + 8) >= 64) { memcpy(m->patched, q + 8, 64); m->patched[64] = 0; }
    if ((q = strstr(s, "orig=")) && strlen(q + 5) >= 64) { memcpy(m->orig, q + 5, 64); m->orig[64] = 0; }
    if ((q = strstr(s, "mode=")) && sscanf(q + 5, "%lo", &u) == 1) { m->st.mode = (mode_t)u; m->st.ok = 1; }
    if ((q = strstr(s, "uid=")) && sscanf(q + 4, "%lu", &u) == 1) m->st.uid = (uid_t)u;
    if ((q = strstr(s, "gid=")) && sscanf(q + 4, "%lu", &u) == 1) m->st.gid = (gid_t)u;
    if ((q = strstr(s, "atime=")) && sscanf(q + 6, "%lld", &v) == 1) m->st.a.tv_sec = (time_t)v;
    if ((q = strstr(s, "atime_ns=")) && sscanf(q + 9, "%lld", &v) == 1) m->st.a.tv_nsec = (long)v;
    if ((q = strstr(s, "mtime=")) && sscanf(q + 6, "%lld", &v) == 1) m->st.m.tv_sec = (time_t)v;
    if ((q = strstr(s, "mtime_ns=")) && sscanf(q + 9, "%lld", &v) == 1) m->st.m.tv_nsec = (long)v;
    free(b);
    return m->rate > 0 && m->patched[0] && m->orig[0];
}
static int tpl_meta_write(const char *p, const tpl_meta *m)
{
    char s[640];
    int n = snprintf(s, sizeof s, "rate=%d\npatched=%s\norig=%s\nmode=%lo\nuid=%lu\ngid=%lu\natime=%lld\natime_ns=%ld\nmtime=%lld\nmtime_ns=%ld\n",
                     m->rate, m->patched, m->orig, (unsigned long)m->st.mode, (unsigned long)m->st.uid, (unsigned long)m->st.gid,
                     (long long)m->st.a.tv_sec, (long)m->st.a.tv_nsec, (long long)m->st.m.tv_sec, (long)m->st.m.tv_nsec);
    return tpl_write_file(p, (const uint8_t *)s, (size_t)n, 0600, NULL);
}
static void tpl_store_clean(const char *root, int i)
{
    char bak[TPL_PATH], meta[TPL_PATH], dir[TPL_PATH];
    tpl_store_paths(root, i, bak, meta, dir);
    unlink(bak); unlink(meta); rmdir(dir);          /* rmdir only succeeds when empty */
}

/* 0 = original (known build), >64 = patched by us at that rate, -1 = unknown */
static int tpl_state_of(const char *root, int i, const char *sha, tpl_meta *m)
{
    char meta[TPL_PATH]; tpl_store_paths(root, i, NULL, meta, NULL);
    if (tpl_find(i, sha, NULL)) return 0;
    if (tpl_meta_read(meta, m) && !strcmp(m->patched, sha)) return m->rate;
    return -1;
}
static uint8_t *tpl_load_original(const char *root, int i, size_t *n, const tp_dll **tab, tpl_log_fn log)
{
    char src[TPL_PATH]; tpl_store_paths(root, i, src, NULL, NULL);
    int e = 0; uint8_t *b = tpl_read(src, n, &e);
    if (!b) { log("ERROR: backup of %s is missing (%s: %s). Run: steamcmd +app_update 730 validate", TPL_NAME[i], src, strerror(e)); return NULL; }
    char sha[65]; tp_sha256(b, *n, sha);
    *tab = tpl_find(i, sha, NULL);
    if (!*tab) { free(b); log("ERROR: backup of %s is not a known original (sha %.16s...).", TPL_NAME[i], sha); return NULL; }
    return b;
}

/* ------------------------------------------------------------ patch */
static int tpl_apply(const char *root, int rate, tpl_log_fn log)
{
    if (!tpl_is_cs2(root)) { log("ERROR: not a Linux CS2 server folder (no %s): %s", TPL_REL[0], root); return 0; }
    if (rate < 65 || rate > 1000) { log("ERROR: bad tick rate %d", rate); return 0; }
    if (TPL_NBUILDS == 0) {
        log("ERROR: no Linux CS2 build has been analysed yet, so the tick patch cannot be applied on Linux.");
        log("       Nothing was changed. The server can still run at 64 tick (--tick 64).");
        char p[TPL_PATH]; size_t n;
        for (int i = 0; i < TPL_N; i++) {
            snprintf(p, sizeof p, "%s/%s", root, TPL_REL[i]);
            uint8_t *b = tpl_read(p, &n, NULL); char sha[65];
            if (b) { tp_sha256(b, n, sha); free(b); log("       %s  %zu bytes  sha256 %s", TPL_REL[i], n, sha); }
        }
        return 0;
    }
    uint8_t *src[TPL_N] = {0}; size_t len[TPL_N] = {0}; const tp_dll *tab[TPL_N] = {0};
    int fresh[TPL_N] = {0}, use[TPL_N] = {0}; tpl_meta meta[TPL_N]; tpl_stamp st[TPL_N];
    char dll[TPL_N][TPL_PATH];
    int ok = 1, wrote = 0;
    for (int i = 0; i < TPL_N && ok; i++) {
        snprintf(dll[i], TPL_PATH, "%s/%s", root, TPL_REL[i]);
        if (!tpl_wanted(i)) continue;
        if (i == 2 && !tpl_exists(dll[i])) { log("  %s: not present (fine for a dedicated server)", TPL_NAME[i]); continue; }
        int e = 0; char sha[65]; const char *build = NULL;
        src[i] = tpl_read(dll[i], &len[i], &e);
        if (!src[i]) { log("ERROR: cannot read %s (%s)", dll[i], strerror(e)); ok = 0; break; }
        tp_sha256(src[i], len[i], sha);
        int s = tpl_state_of(root, i, sha, &meta[i]);
        use[i] = 1;
        if (s == 0) {
            tab[i] = tpl_find(i, sha, &build); fresh[i] = 1; st[i] = tpl_get_stamp(dll[i]);
            memset(&meta[i], 0, sizeof meta[i]); strcpy(meta[i].orig, sha); meta[i].st = st[i];
            log("  %s: original 64 tick, CS2 %s", TPL_NAME[i], build);
            continue;
        }
        if (s > 0) {
            free(src[i]);
            src[i] = tpl_load_original(root, i, &len[i], &tab[i], log);
            if (!src[i]) { ok = 0; break; }
            st[i] = meta[i].st;
            log("  %s: currently %d tick, re-patching from the backup", TPL_NAME[i], s);
            continue;
        }
        log("ERROR: %s is not a supported CS2 build (sha256 %s).", TPL_NAME[i], sha);
        ok = 0;
    }
    if (ok && !use[0]) { log("ERROR: %s is not covered by the tables.", TPL_NAME[0]); ok = 0; }
    for (int i = 0; i < TPL_N && ok; i++) {
        if (!use[i]) continue;
        char err[128];
        if (tp_patch_buffer(tab[i], src[i], len[i], rate, err, sizeof err) < 0) { log("ERROR: %s: %s", TPL_NAME[i], err); ok = 0; }
    }
    /* back up first, verify, then replace */
    for (int i = 0; i < TPL_N && ok; i++) {
        if (!use[i]) continue;
        char bak[TPL_PATH], mp[TPL_PATH], dir[TPL_PATH]; int e = 0;
        tpl_store_paths(root, i, bak, mp, dir);
        if (fresh[i]) {
            if (tpl_mkdirs(dir)) { log("ERROR: cannot create %s (%s)", dir, strerror(errno)); ok = 0; break; }
            size_t on; uint8_t *ob = tpl_read(dll[i], &on, &e);
            if (!ob || !tpl_write_file(bak, ob, on, 0600, &e)) { free(ob); log("ERROR: cannot write backup %s (%s)", bak, strerror(e)); ok = 0; break; }
            free(ob);
            size_t bn; uint8_t *bb = tpl_read(bak, &bn, &e); char bs[65] = "";
            if (bb) { tp_sha256(bb, bn, bs); free(bb); }
            if (strcmp(bs, tab[i]->sha256)) { log("ERROR: backup of %s did not verify - nothing replaced", TPL_NAME[i]); ok = 0; break; }
        }
        if (!tpl_write_replace(dll[i], src[i], len[i], st[i].ok ? st[i].mode : 0755, &e)) {
            log("ERROR: cannot write %s (%s)%s", dll[i], strerror(e), e == EACCES || e == EPERM ? " - run as the user that owns the server files" : "");
            ok = 0; break;
        }
        wrote++;
        tpl_put_stamp(dll[i], &st[i]);
        meta[i].rate = rate; tp_sha256(src[i], len[i], meta[i].patched);
        if (!meta[i].orig[0]) strcpy(meta[i].orig, tab[i]->sha256);
        meta[i].st = st[i];
        tpl_meta_write(mp, &meta[i]);
        log("  %s: patched to %d tick (%u sites + 4 constants)", TPL_REL[i], rate, tab[i]->nsites);
    }
    if (!ok) log(wrote ? "Patch failed part-way; run: cs2-server restore" : "Nothing was changed.");
    for (int i = 0; i < TPL_N; i++) free(src[i]);
    return ok;
}

/* ------------------------------------------------------------ restore */
static int tpl_restore(const char *root, tpl_log_fn log)
{
    if (!tpl_is_cs2(root)) { log("ERROR: not a Linux CS2 server folder: %s", root); return 0; }
    int all = 1;
    for (int i = 0; i < TPL_N; i++) {
        char dll[TPL_PATH], bak[TPL_PATH], mp[TPL_PATH]; snprintf(dll, sizeof dll, "%s/%s", root, TPL_REL[i]);
        tpl_store_paths(root, i, bak, mp, NULL);
        if (!tpl_exists(dll)) { if (i == 2) continue; log("  %s: missing", TPL_REL[i]); all = 0; continue; }
        int e = 0; size_t n; char sha[65];
        uint8_t *cur = tpl_read(dll, &n, &e);
        if (!cur) { log("ERROR: cannot read %s (%s)", dll, strerror(e)); all = 0; continue; }
        tp_sha256(cur, n, sha); free(cur);
        tpl_meta m; int s = tpl_state_of(root, i, sha, &m);
        if (s == 0) {
            tpl_meta om; if (tpl_meta_read(mp, &om) && !strcmp(om.orig, sha)) tpl_put_stamp(dll, &om.st);
            tpl_store_clean(root, i);
            log("  %s: 64 tick (original)", TPL_REL[i]);
            continue;
        }
        if (s < 0) {
            if (tpl_exists(bak)) { tpl_store_clean(root, i); log("  %s: changed by something else (CS2 update?) - left alone, old backup discarded", TPL_REL[i]); }
            else log("  %s: not patched by this tool (left alone)", TPL_REL[i]);
            continue;
        }
        const tp_dll *tab = NULL; size_t on;
        uint8_t *ob = tpl_load_original(root, i, &on, &tab, log);
        if (!ob) { all = 0; continue; }
        if (!tpl_write_replace(dll, ob, on, m.st.ok ? m.st.mode : 0755, &e)) { free(ob); log("  %s: cannot write (%s)", TPL_REL[i], strerror(e)); all = 0; continue; }
        free(ob);
        tpl_put_stamp(dll, &m.st);
        uint8_t *chk = tpl_read(dll, &n, &e); char cs[65] = "";
        if (chk) { tp_sha256(chk, n, cs); free(chk); }
        if (!tpl_find(i, cs, NULL)) { log("ERROR: %s did not verify after restore - backup kept", TPL_REL[i]); all = 0; continue; }
        tpl_store_clean(root, i);
        log("  %s: restored 64 tick (SHA-256, mode and times as before; backup removed)", TPL_REL[i]);
    }
    return all;
}

/* common patched rate, 64 if all original, 0 if mixed/unknown */
static int tpl_status(const char *root, tpl_log_fn log)
{
    int common = -1;
    for (int i = 0; i < TPL_N; i++) {
        char dll[TPL_PATH]; snprintf(dll, sizeof dll, "%s/%s", root, TPL_REL[i]);
        size_t n; char sha[65]; int r = 0; const char *build = NULL;
        uint8_t *b = tpl_read(dll, &n, NULL);
        if (!b) { if (i == 2) continue; if (log) log("  %s: missing", TPL_REL[i]); common = 0; continue; }
        tp_sha256(b, n, sha); free(b);
        tpl_meta m; int s = tpl_state_of(root, i, sha, &m);
        if (s == 0) { tpl_find(i, sha, &build); r = 64; if (log) log("  %s: 64 tick (CS2 %s)", TPL_REL[i], build); }
        else if (s > 0) { r = s; if (log) log("  %s: patched %d tick", TPL_REL[i], s); }
        else {
            /* not in any table: original 64 tick unless we have a backup for it */
            char bak[TPL_PATH]; tpl_store_paths(root, i, bak, NULL, NULL);
            if (tpl_exists(bak)) { if (log) log("  %s: unknown (changed since it was patched - CS2 update?) sha %.16s...", TPL_REL[i], sha); }
            else { r = 64; if (log) log("  %s: 64 tick (not patched; build not in the Linux tables, sha %.16s...)", TPL_REL[i], sha); }
            if (i == 2 && r == 64) continue;     /* libclient.so does not decide the server's rate */
        }
        if (common == -1) common = r; else if (common != r) common = 0;
    }
    return common < 0 ? 0 : common;
}
