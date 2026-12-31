/* zcsr_runtime_config — runtime theme discovery + .zcstheme loading. C17. */
#include "zcsr_runtime_config.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define ZCSR_RC_PATH_CAP 1024u
#define ZCSR_RC_FILE_CAP (64u * 1024u)

static void rc_copy(char *out, size_t cap, const char *s) {
    size_t len;
    if (!out || cap == 0u) return;
    if (!s) { out[0] = '\0'; return; }
    len = strlen(s);
    if (len >= cap) len = cap - 1u;
    memcpy(out, s, len);
    out[len] = '\0';
}

bool zcsr_runtime_config_user_dir(char *out, size_t cap) {
    const char *env;
    if (!out || cap == 0u) return false;
    out[0] = '\0';
    env = getenv("ZCSR_RUNTIME_CONFIG_DIR");
    if (env && env[0]) { rc_copy(out, cap, env); return true; }
    env = getenv("APPDATA");
    if (env && env[0]) {
        if (snprintf(out, cap, "%s/ZCSR/Runtime", env) >= (int)cap) { out[0] = '\0'; return false; }
        return true;
    }
    env = getenv("XDG_CONFIG_HOME");
    if (env && env[0]) {
        if (snprintf(out, cap, "%s/zcsr/runtime", env) >= (int)cap) { out[0] = '\0'; return false; }
        return true;
    }
    env = getenv("HOME");
    if (env && env[0]) {
        if (snprintf(out, cap, "%s/.config/zcsr/runtime", env) >= (int)cap) { out[0] = '\0'; return false; }
        return true;
    }
    return false;
}

bool zcsr_runtime_config_layer_path(const char *dir, const char *file_name,
                                    char *out, size_t cap) {
    if (!dir || !dir[0] || !file_name || !file_name[0] || !out || cap == 0u) return false;
    if (snprintf(out, cap, "%s/%s", dir, file_name) >= (int)cap) { out[0] = '\0'; return false; }
    return true;
}

static bool rc_read_file(const char *path, char *buf, size_t cap, size_t *out_len) {
    FILE *f;
    size_t n;
    if (!path || !path[0] || !buf || cap == 0u) return false;
    f = fopen(path, "rb");
    if (!f) return false;
    n = fread(buf, 1u, cap - 1u, f);
    fclose(f);
    buf[n] = '\0';
    if (out_len) *out_len = n;
    return true;
}

/* Reads one layer: text parse of `<dir>/theme.zcstheme`; when the file is
 * absent, unreadable, malformed, or has no preset=, looks at `<dir>/theme.ini`
 * for `theme=dark|light|system` (system -> dark). Returns true when the layer
 * was usable. out_ini_mode / out_from_ini report the preset contribution. */
static bool rc_load_layer(const char *dir, uim_ThemeData *out, bool *out_from_ini,
                          bool *out_ini_used) {
    static char text[ZCSR_RC_FILE_CAP];
    char path[ZCSR_RC_PATH_CAP];
    uim_ThemeDataError err;
    size_t len = 0u;
    bool loaded = false;
    if (out_from_ini) *out_from_ini = false;
    if (out_ini_used) *out_ini_used = false;
    memset(out, 0, sizeof(*out));
    if (dir && dir[0] && zcsr_runtime_config_layer_path(dir, "theme.zcstheme", path, sizeof(path)) &&
        rc_read_file(path, text, sizeof(text), &len)) {
        memset(&err, 0, sizeof(err));
        if (uim_theme_data_parse(out, text, len, &err) == uim_OK) loaded = true;
        else memset(out, 0, sizeof(*out)); /* malformed layer ignored entirely */
    }
    if ((!loaded || !out->has_preset) && dir && dir[0] &&
        zcsr_runtime_config_layer_path(dir, "theme.ini", path, sizeof(path)) &&
        rc_read_file(path, text, sizeof(text), &len)) {
        const char *p = strstr(text, "theme=");
        if (p) {
            p += 6;
            while (*p == ' ' || *p == '\t') p++;
            if (strncmp(p, "dark", 4) == 0) { out->has_preset = true; out->preset = uim_THEME_DARK; }
            else if (strncmp(p, "light", 5) == 0) { out->has_preset = true; out->preset = uim_THEME_LIGHT; }
            else if (strncmp(p, "system", 6) == 0) { out->has_preset = true; out->preset = uim_THEME_DARK; }
            if (out->has_preset) {
                if (out_from_ini) *out_from_ini = true;
                if (out_ini_used) *out_ini_used = true;
                loaded = true;
            }
        }
    } else if (!loaded && dir && dir[0] &&
               zcsr_runtime_config_layer_path(dir, "theme.ini", path, sizeof(path))) {
        /* .zcstheme absent: legacy theme.ini alone may supply the preset. */
        if (rc_read_file(path, text, sizeof(text), &len)) {
            const char *p = strstr(text, "theme=");
            if (p) {
                p += 6;
                while (*p == ' ' || *p == '\t') p++;
                if (strncmp(p, "dark", 4) == 0) { out->has_preset = true; out->preset = uim_THEME_DARK; }
                else if (strncmp(p, "light", 5) == 0) { out->has_preset = true; out->preset = uim_THEME_LIGHT; }
                else if (strncmp(p, "system", 6) == 0) { out->has_preset = true; out->preset = uim_THEME_DARK; }
                if (out->has_preset) {
                    if (out_from_ini) *out_from_ini = true;
                    if (out_ini_used) *out_ini_used = true;
                    loaded = true;
                }
            }
        }
    }
    return loaded;
}

/* --theme <path>: reads a single .zcstheme file as the user layer. */
static bool rc_load_cli_layer(const char *path, uim_ThemeData *out) {
    static char text[ZCSR_RC_FILE_CAP];
    uim_ThemeDataError err;
    size_t len = 0u;
    memset(out, 0, sizeof(*out));
    if (!path || !path[0] || !rc_read_file(path, text, sizeof(text), &len)) return false;
    memset(&err, 0, sizeof(err));
    return uim_theme_data_parse(out, text, len, &err) == uim_OK;
}

uim_Result zcsr_runtime_config_init_theme(uim_Theme *theme, uim_ThemeMode fallback_mode,
                                          float host_dpi, float base_font_px,
                                          const char *project_dir, const char *cli_theme,
                                          zcsr_RuntimeConfigStatus *status) {
    uim_ThemeData project_data;
    uim_ThemeData user_data;
    char user_dir[ZCSR_RC_PATH_CAP];
    bool has_project, has_user = false;
    bool project_ini = false, user_ini = false;
    zcsr_RuntimeConfigStatus st;
    uim_Result rc;
    memset(&st, 0, sizeof(st));
    memset(&project_data, 0, sizeof(project_data));
    memset(&user_data, 0, sizeof(user_data));
    has_project = rc_load_layer(project_dir, &project_data, &project_ini, NULL);
    st.project_loaded = has_project;
    st.project_legacy_used = project_ini;
    if (cli_theme && cli_theme[0]) {
        st.cli_theme_used = true;
        has_user = rc_load_cli_layer(cli_theme, &user_data);
    } else if (zcsr_runtime_config_user_dir(user_dir, sizeof(user_dir))) {
        has_user = rc_load_layer(user_dir, &user_data, &user_ini, NULL);
    }
    st.user_loaded = has_user;
    st.user_legacy_used = user_ini;
    (void)has_project;
    (void)has_user;
    rc = uim_theme_init_with_data(theme, fallback_mode, host_dpi, base_font_px,
                                  &project_data, &user_data);
    st.init_result = rc;
    if (status) *status = st;
    return rc;
}
