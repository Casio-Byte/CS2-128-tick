/*
 * test_linux_tables.c - patch copies of the Linux libraries with the real tables (sites_linux.h)
 * at 128 and 256 tick and write <lib>.<rate>.so next to them; then run tools/elf/elfverify.py.
 *   gcc -O2 -o test_linux_tables engine/test_linux_tables.c && ./test_linux_tables /path/to/libs
 */
#include <stdio.h>
#include <stdlib.h>
#include "tickpatch.h"
#include "sites_linux.h"

int main(int argc, char **argv)
{
    if (argc < 2) { fprintf(stderr, "usage: %s <dir with libengine2.so libserver.so libclient.so>\n", argv[0]); return 2; }
    const char *names[3] = { "libengine2.so", "libserver.so", "libclient.so" };
    int bad = 0;
    for (int i = 0; i < 3; i++) {
        char p[4096]; snprintf(p, sizeof p, "%s/%s", argv[1], names[i]);
        FILE *f = fopen(p, "rb"); if (!f) { printf("%s: missing\n", names[i]); bad++; continue; }
        fseek(f, 0, SEEK_END); long n = ftell(f); rewind(f);
        uint8_t *orig = malloc(n), *b = malloc(n);
        if (fread(orig, 1, n, f) != (size_t)n) { printf("read error\n"); return 1; }
        fclose(f);
        char sha[65]; tp_sha256(orig, n, sha);
        const tp_dll *t = TPL_BUILD_1420[i];
        if (strcmp(sha, t->sha256)) { printf("%s: sha mismatch\n", names[i]); bad++; continue; }
        int rates[2] = { 128, 256 };
        for (int r = 0; r < 2; r++) {
            memcpy(b, orig, n); char err[128];
            int e = tp_patch_buffer(t, b, n, rates[r], err, sizeof err);
            if (e < 0) { printf("%s %d: %s\n", names[i], rates[r], err); bad++; continue; }
            size_t ch = 0; for (long k = 0; k < n; k++) ch += orig[k] != b[k];
            snprintf(p, sizeof p, "%s/%.*s.%d.so", argv[1], (int)(strlen(names[i]) - 3), names[i], rates[r]);
            FILE *o = fopen(p, "wb"); fwrite(b, 1, n, o); fclose(o);
            printf("%s %d: %d edits, %zu bytes changed -> %s\n", names[i], rates[r], e, ch, p);
        }
        free(orig); free(b);
    }
    return bad ? 1 : 0;
}
