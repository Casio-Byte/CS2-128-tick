/*
 * test_posix.c - self-test of the Linux file layer (tp_files_posix.h) with a synthetic
 * table: makes fake libengine2.so / libserver.so files, then checks patch 128 -> 256 ->
 * restore (bytes, SHA-256, mode, mtime identical; backup removed), refusal of unknown
 * files, and that an unpatched build stays untouched.
 *   gcc -O2 -o test_posix engine/test_posix.c && ./test_posix /tmp/somewhere
 */
#define TPL_CUSTOM_TABLES
#include <stdint.h>
#include "tickpatch.h"
static tp_site S_ENG[2], S_SRV[2];
static tp_dll T_ENG, T_SRV;
static char SHA_ENG[65], SHA_SRV[65];
static const tp_dll *TB[3] = { &T_ENG, &T_SRV, NULL };
#define TPL_NBUILDS 1
static const tp_dll *const *tpl_builds[1] = { TB };
static const char *tpl_build_names[1] = { "TEST" };
#include "tp_files_posix.h"

static int fails = 0;
static int IS_DIR_TEST(const char *p) { struct stat x; return stat(p, &x) == 0 && S_ISDIR(x.st_mode); }
#define CHECK(c, m) do { if (c) printf("  ok   %s\n", m); else { printf("  FAIL %s\n", m); fails++; } } while (0)
static void L(const char *fmt, ...) { va_list a; va_start(a, fmt); printf("    | "); vprintf(fmt, a); printf("\n"); va_end(a); }

/* file: random bytes, a float site (movss xmm0,[rip+X]) at 0x100, an imm site at 0x200, 0xCC padding */
static void make(const char *p, size_t n, uint32_t seed, tp_dll *t, tp_site *s, char *sha)
{
    uint8_t *b = malloc(n); uint32_t x = seed;
    for (size_t i = 0; i < n; i++) { x = x * 1103515245u + 12345u; b[i] = (uint8_t)(x >> 16); }
    memset(b + 0x800, 0xCC, 8); memset(b + 0x900, 0xCC, 16);
    int32_t d0 = 0x1234; memcpy(b + 0x104, &d0, 4);
    float f = 1.0f / 64.0f; memcpy(b + 0x204, &f, 4);
    s[0].off = 0x104; s[0].type = 0; s[0].kind = 1; memcpy(s[0].orig, b + 0x104, 4); s[0].newdisp = (int32_t)(0x800 + 4 - (0x104 + 4));
    s[1].off = 0x204; s[1].type = 1; s[1].kind = 1; memcpy(s[1].orig, b + 0x204, 4); s[1].newdisp = 0;
    tp_sha256(b, n, sha);
    t->rel = L"x"; t->size = (uint32_t)n; t->sha256 = sha; t->fpad_off = 0x800; t->dpad_off = 0x900; t->sites = s; t->nsites = 2;
    tpl_write_file(p, b, n, 0755, NULL);
    struct timespec ts[2] = { { 1600000000, 123456789 }, { 1600000000, 987654321 } }; utimensat(AT_FDCWD, p, ts, 0);
    free(b);
}
static void shaf(const char *p, char *o) { size_t n; uint8_t *b = tpl_read(p, &n, NULL); if (b) { tp_sha256(b, n, o); free(b); } else strcpy(o, "-"); }

int main(int argc, char **argv)
{
    if (argc < 2) { fprintf(stderr, "usage: test_posix <empty dir>\n"); return 2; }
    char root[TPL_PATH], store[TPL_PATH], e[TPL_PATH], s[TPL_PATH], d[TPL_PATH];
    snprintf(root, sizeof root, "%s/srv", argv[1]); snprintf(store, sizeof store, "%s/store", argv[1]);
    tpl_set_store(store);
    snprintf(d, sizeof d, "%s/game/bin/linuxsteamrt64", root); tpl_mkdirs(d);
    snprintf(d, sizeof d, "%s/game/csgo/bin/linuxsteamrt64", root); tpl_mkdirs(d);
    snprintf(e, sizeof e, "%s/%s", root, TPL_REL[0]); snprintf(s, sizeof s, "%s/%s", root, TPL_REL[1]);
    make(e, 70000, 1, &T_ENG, S_ENG, SHA_ENG); make(s, 90000, 2, &T_SRV, S_SRV, SHA_SRV);
    chmod(s, 0750);
    struct stat st0e, st0s; stat(e, &st0e); stat(s, &st0s);

    printf("status of originals\n");
    CHECK(tpl_status(root, L) == 64, "status 64");
    printf("patch 128\n");
    CHECK(tpl_apply(root, 128, L), "apply 128");
    CHECK(tpl_status(root, L) == 128, "status 128");
    { size_t n; uint8_t *b = tpl_read(e, &n, NULL); float f; memcpy(&f, b + 0x204, 4); float pf; memcpy(&pf, b + 0x804, 4);
      int32_t dd; memcpy(&dd, b + 0x104, 4);
      CHECK(f == 1.0f / 128.0f, "imm site = 1/128"); CHECK(pf == 1.0f / 128.0f, "pad constant = 1/128");
      CHECK(dd == (int32_t)(0x800 + 4 - 0x108), "disp redirected to the new constant"); free(b); }
    struct stat st1; stat(s, &st1);
    CHECK((st1.st_mode & 07777) == 0750 && st1.st_mtim.tv_sec == st0s.st_mtim.tv_sec && st1.st_mtim.tv_nsec == st0s.st_mtim.tv_nsec, "patched file keeps mode + mtime");
    printf("re-patch 256 (from the backup)\n");
    CHECK(tpl_apply(root, 256, L), "apply 256");
    CHECK(tpl_status(root, L) == 256, "status 256");
    printf("restore\n");
    CHECK(tpl_restore(root, L), "restore");
    char h[65]; shaf(e, h); CHECK(!strcmp(h, SHA_ENG), "libengine2.so SHA-256 = original");
    shaf(s, h); CHECK(!strcmp(h, SHA_SRV), "libserver.so SHA-256 = original");
    struct stat st2; stat(s, &st2);
    CHECK((st2.st_mode & 07777) == 0750 && st2.st_mtim.tv_sec == st0s.st_mtim.tv_sec && st2.st_mtim.tv_nsec == st0s.st_mtim.tv_nsec, "mode + mtime as before");
    char bak[TPL_PATH], dir[TPL_PATH]; tpl_store_paths(root, 0, bak, NULL, dir);
    CHECK(!tpl_exists(bak) && !IS_DIR_TEST(dir), "backup removed");
    { char t[TPL_PATH]; snprintf(t, sizeof t, "%s.tptmp", e); CHECK(!tpl_exists(t), "no temp files left"); }
    printf("unknown build is refused and untouched\n");
    { size_t n; uint8_t *b = tpl_read(s, &n, NULL); b[5] ^= 1; tpl_write_file(s, b, n, 0750, NULL); free(b);
      char before[65]; shaf(s, before); shaf(e, h);
      CHECK(!tpl_apply(root, 128, L), "apply refused");
      char after[65], eh[65]; shaf(s, after); shaf(e, eh);
      CHECK(!strcmp(before, after) && !strcmp(eh, SHA_ENG), "both files unchanged (all-or-nothing)"); }
    printf("%s\n", fails ? "SOME TESTS FAILED" : "ALL TESTS PASSED");
    return fails ? 1 : 0;
}
