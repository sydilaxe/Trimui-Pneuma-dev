/* SPDX-License-Identifier: GPL-3.0-or-later */
/* what update.c needs to know of this app. To release: the version here and in README.md's first line, then the workflow with v<version> */
#pragma once
#include <string.h>
#define APP_NAME "Pneuma"
#define APP_BINARY "pneuma"
#define APP_VERSION "0.16.0"
#define APP_REPO "sydilaxe/Trimui-Pneuma-dev"
#define APP_ENV "PN"
/* the player's own files: never written */
static int mine(const char *rel, int exists)
{
    (void)exists;
    static const char *const f[] = {"pneuma.txt", "pneuma.new", "tunings.txt", "audio.txt", "log.txt", "sysinfo.txt", "driver.run", "driver-off.txt", "pipewire-off.txt", "no_keep_awake"};
    for (unsigned i = 0; i < sizeof f / sizeof *f; i++) if (!strcmp(rel, f[i])) return 1;
    return !strncmp(rel, "phrases/", 8) || !strncmp(rel, "presets/", 8);
}
