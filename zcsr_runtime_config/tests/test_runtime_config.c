/* test_runtime_config.c — runtime theme config precedence / legacy fallback. */
#include "zcsr_runtime_config.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int fails = 0;
#define CK(cond, label) do { if (!(cond)) { printf("FAIL: %s\n", label); fails++; } } while (0)

static void write_file(const char *path, const char *text) {
    FILE *f = fopen(path, "wb");
    if (!f) { printf("cannot write %s\n", path); fails++; return; }
    fwrite(text, 1u, strlen(text), f);
    fclose(f);
}

int main(void) {
    uim_Theme t;
    zcsr_RuntimeConfigStatus st;
    char dir[512], path[600], userdir[600];
    const char *base = getenv("TEMP");
    if (!base || !base[0]) base = ".";
    snprintf(dir, sizeof(dir), "%s/zcsr_rc_test_%s", base, "project");
    snprintf(userdir, sizeof(userdir), "%s/zcsr_rc_test_%s", base, "user");
#ifdef _WIN32
    {
        char cmd[700];
        snprintf(cmd, sizeof(cmd), "cmd /c if not exist \"%s\" mkdir \"%s\"", dir, dir);
        (void)system(cmd);
        snprintf(cmd, sizeof(cmd), "cmd /c if not exist \"%s\" mkdir \"%s\"", userdir, userdir);
        (void)system(cmd);
    }
#else
    {
        char cmd[700];
        snprintf(cmd, sizeof(cmd), "mkdir -p \"%s\" \"%s\"", dir, userdir);
        (void)system(cmd);
    }
#endif
#ifdef _WIN32
    _putenv_s("ZCSR_RUNTIME_CONFIG_DIR", userdir);
#else
    setenv("ZCSR_RUNTIME_CONFIG_DIR", userdir, 1);
#endif
    /* Clean any leftovers from a previous run. */
    snprintf(path, sizeof(path), "%s/theme.zcstheme", dir); remove(path);
    snprintf(path, sizeof(path), "%s/theme.ini", dir); remove(path);
    snprintf(path, sizeof(path), "%s/theme.zcstheme", userdir); remove(path);
    snprintf(path, sizeof(path), "%s/theme.ini", userdir); remove(path);
    snprintf(path, sizeof(path), "%s/cli.zcstheme", dir); remove(path);

    /* 1. Missing layers: fallback mode used, ui_scale 1. */
    CK(zcsr_runtime_config_init_theme(&t, uim_THEME_LIGHT, 1.0f, 16.0f, dir, NULL, &st) == uim_OK,
       "missing layers ok");
    CK(t.mode == uim_THEME_LIGHT && fabsf(t.ui_scale - 1.0f) < 1e-4f, "fallback mode + ui_scale 1");

    /* 2. Project layer supplies preset light + ui.scale; user layer overrides ui.scale. */
    snprintf(path, sizeof(path), "%s/theme.zcstheme", dir);
    write_file(path, "preset=light\nui.scale=1.25\nradius.md=6\n");
    CK(zcsr_runtime_config_init_theme(&t, uim_THEME_DARK, 1.0f, 16.0f, dir, NULL, &st) == uim_OK,
       "project layer ok");
    CK(st.project_loaded && t.mode == uim_THEME_LIGHT && fabsf(t.ui_scale - 1.25f) < 1e-4f,
       "project preset + ui.scale applied");
    snprintf(path, sizeof(path), "%s/theme.zcstheme", userdir);
    write_file(path, "ui.scale=0.75\n");
    CK(zcsr_runtime_config_init_theme(&t, uim_THEME_DARK, 1.0f, 16.0f, dir, NULL, &st) == uim_OK,
       "user layer ok");
    CK(st.user_loaded && t.mode == uim_THEME_LIGHT && fabsf(t.ui_scale - 0.75f) < 1e-4f,
       "user ui.scale overrides project, project preset survives");

    /* 3. --theme replaces the user layer. */
    {
        char cli[600];
        snprintf(cli, sizeof(cli), "%s/cli.zcstheme", dir);
        write_file(cli, "preset=dark\nui.scale=1.5\n");
        CK(zcsr_runtime_config_init_theme(&t, uim_THEME_LIGHT, 1.0f, 16.0f, dir, cli, &st) == uim_OK,
           "cli theme ok");
        CK(st.cli_theme_used && t.mode == uim_THEME_DARK && fabsf(t.ui_scale - 1.5f) < 1e-4f,
           "--theme overrides user layer");
    }

    /* 4. Malformed project layer is ignored (not an error). */
    snprintf(path, sizeof(path), "%s/theme.zcstheme", dir);
    write_file(path, "preset=purple\n");
    {
        char userpath[600];
        snprintf(userpath, sizeof(userpath), "%s/theme.zcstheme", userdir);
        write_file(userpath, "");
    }
    CK(zcsr_runtime_config_init_theme(&t, uim_THEME_DARK, 1.0f, 16.0f, dir, NULL, &st) == uim_OK,
       "malformed project ignored");
    CK(!st.project_loaded && t.mode == uim_THEME_DARK, "bad preset not applied");

    /* 5. Legacy theme.ini: only when .zcstheme has no preset=. */
    snprintf(path, sizeof(path), "%s/theme.zcstheme", dir);
    remove(path);
    snprintf(path, sizeof(path), "%s/theme.ini", dir);
    write_file(path, "theme=light\n");
    CK(zcsr_runtime_config_init_theme(&t, uim_THEME_DARK, 1.0f, 16.0f, dir, NULL, &st) == uim_OK,
       "legacy ini ok");
    CK(st.project_legacy_used && t.mode == uim_THEME_LIGHT, "legacy theme.ini light applied");
    write_file(path, "theme=system\n");
    CK(zcsr_runtime_config_init_theme(&t, uim_THEME_LIGHT, 1.0f, 16.0f, dir, NULL, &st) == uim_OK,
       "legacy system ok");
    CK(t.mode == uim_THEME_DARK, "legacy system maps to dark");
    /* .zcstheme with preset wins over theme.ini */
    snprintf(path, sizeof(path), "%s/theme.zcstheme", dir);
    write_file(path, "preset=light\n");
    CK(zcsr_runtime_config_init_theme(&t, uim_THEME_DARK, 1.0f, 16.0f, dir, NULL, &st) == uim_OK,
       "zcstheme preset wins");
    CK(t.mode == uim_THEME_LIGHT && !st.project_legacy_used, "ini ignored when zcstheme has preset");
    /* .zcstheme without preset + theme.ini supplies preset */
    write_file(path, "ui.scale=1.5\n");
    CK(zcsr_runtime_config_init_theme(&t, uim_THEME_DARK, 1.0f, 16.0f, dir, NULL, &st) == uim_OK,
       "zcstheme without preset + ini");
    CK(t.mode == uim_THEME_DARK && fabsf(t.ui_scale - 1.5f) < 1e-4f && st.project_legacy_used,
       "preset from ini with other keys from zcstheme");

    printf("runtime_config: %s (%d failures)\n", fails == 0 ? "PASS" : "FAIL", fails);
    return fails == 0 ? 0 : 1;
}
