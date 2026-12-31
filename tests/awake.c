/* the processor put back at full speed, in a stand-in for the system's folders */
#include "../src/awake.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
static int bad; static char root[64], p[2][200];
static void ok(const char *w, int y) { if (!y) bad++; printf("%s %s\n", y ? "ok  " : "FAIL", w); }
static void put(int k, const char *t) { FILE *f = fopen(p[k], "w"); fputs(t, f); fclose(f); }
static int is(int k, const char *t) { char b[60] = ""; FILE *f = fopen(p[k], "r"); if (f) { if (!fgets(b, 60, f)) *b = 0; fclose(f); } b[strcspn(b, "\n")] = 0; return !strcmp(b, t); }
int main(void)
{
    char was[40], c[300]; strcpy(root, "/tmp/awakeXXXXXX"); if (!mkdtemp(root)) return 1;
    ok("no such folders: nothing to be done", awake_look(root, was, sizeof was) == 0);
    for (int k = 0; k < 2; k++) { snprintf(c, sizeof c, "mkdir -p %s/sys/devices/system/cpu/cpufreq/policy%d", root, k); if (system(c)) return 1; snprintf(p[k], sizeof p[k], "%s/sys/devices/system/cpu/cpufreq/policy%d/scaling_governor", root, k); }
    put(0, "performance\n"); put(1, "performance\n"); ok("at full speed it is left alone", awake_look(root, was, sizeof was) == 0 && !*was);
    put(1, "powersave\n"); ok("slowed by the system: put back, and it says from what", awake_look(root, was, sizeof was) == 1 && is(0, "performance") && is(1, "performance") && !strcmp(was, "powersave"));
    put(0, "schedutil\n"); ok("and after that, left on another", awake_look(root, was, sizeof was) == 1 && is(0, "performance") && !strcmp(was, "schedutil"));
    ok("then there is nothing more to do", awake_look(root, was, sizeof was) == 0);
    if (geteuid()) { put(0, "powersave\n"); chmod(p[0], 0444); ok("what can't be set is said", awake_look(root, was, sizeof was) == -1); }
    for (int k = 0; k < 2; k++) unlink(p[k]);
    for (int k = 0; k < 2; k++) *strrchr(p[k], '/') = 0, rmdir(p[k]);
    static const char *const d[] = {"/sys/devices/system/cpu/cpufreq", "/sys/devices/system/cpu", "/sys/devices/system", "/sys/devices", "/sys", ""}; for (int i = 0; i < 6; i++) snprintf(c, sizeof c, "%s%s", root, d[i]), rmdir(c);
    return bad > 0;
}
