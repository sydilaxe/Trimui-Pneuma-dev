/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "awake.h"
#include <glob.h>
#include <stdio.h>
#include <string.h>
int awake_look(const char *root, char *was, int n)
{
    static const char *const at[] = {"/sys/devices/system/cpu/cpufreq/policy*/scaling_governor", "/sys/devices/system/cpu/cpu*/cpufreq/scaling_governor"};
    int r = 0; if (n > 0) *was = 0;
    for (int k = 0; k < 2; k++) {
        char p[300]; glob_t g; snprintf(p, sizeof p, "%s%s", root, at[k]); if (glob(p, 0, NULL, &g)) continue;
        for (size_t i = 0; i < g.gl_pathc; i++) {
            char now[40] = ""; FILE *f = fopen(g.gl_pathv[i], "r"); if (!f) continue;
            if (!fgets(now, sizeof now, f)) *now = 0;
            fclose(f); now[strcspn(now, "\r\n")] = 0; if (!*now || !strcmp(now, "performance")) continue;
            int ok = 0; f = fopen(g.gl_pathv[i], "w"); if (f) { ok = fputs("performance\n", f) >= 0; ok &= fclose(f) == 0; }
            snprintf(was, (size_t)n, "%s", now); r = !ok ? -1 : r < 0 ? r : 1;
        }
        globfree(&g); return r;
    }
    return 0;
}
