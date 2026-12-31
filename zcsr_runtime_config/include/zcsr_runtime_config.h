#ifndef ZCSR_RUNTIME_CONFIG_H
#define ZCSR_RUNTIME_CONFIG_H
/* zcsr_runtime_config — runtime theme discovery + .zcstheme loading
 * Pure C17: file IO + UIM header-only theme parser, no
 * window/renderer dependency. Layer precedence: --theme (replaces user layer)
 * > user dir > project dir; legacy theme.ini supplies only the preset fallback.
 * 中文：运行时主题配置：--theme 替换用户层，用户目录 > 项目目录；
 * 仅当 .zcstheme 不存在或无 preset= 时读取同目录 theme.ini 的 theme=。 */
#include "uim_theme.h"
#include "uim_theme_data.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct zcsr_RuntimeConfigStatus {
    uim_Result init_result;     /* from uim_theme_init_with_data */
    bool project_loaded;        /* project theme.zcstheme parsed OK */
    bool user_loaded;           /* user layer (theme.zcstheme or --theme) parsed OK */
    bool project_legacy_used;   /* theme.ini in project dir supplied preset */
    bool user_legacy_used;      /* theme.ini in user dir supplied preset */
    bool cli_theme_used;        /* --theme path was provided */
} zcsr_RuntimeConfigStatus;

/* Resolves the user config directory:
 *   $ZCSR_RUNTIME_CONFIG_DIR > %APPDATA%/ZCSR/Runtime >
 *   $XDG_CONFIG_HOME/zcsr/runtime > $HOME/.config/zcsr/runtime
 * out is NUL-terminated; returns false when no directory can be derived. */
bool zcsr_runtime_config_user_dir(char *out, size_t cap);

/* Resolves <dir>/theme.zcstheme (or theme.ini); false on overflow. */
bool zcsr_runtime_config_layer_path(const char *dir, const char *file_name,
                                    char *out, size_t cap);

/* Initializes `theme` from project_dir + user layer (or cli_theme replacing
 * the user layer). Missing/unreadable/malformed layers are ignored (a
 * malformed layer contributes nothing; never an error). fallback_mode is used
 * when no preset is supplied by any layer. status may be NULL. */
uim_Result zcsr_runtime_config_init_theme(uim_Theme *theme, uim_ThemeMode fallback_mode,
                                          float host_dpi, float base_font_px,
                                          const char *project_dir, const char *cli_theme,
                                          zcsr_RuntimeConfigStatus *status);

#ifdef __cplusplus
}
#endif
#endif /* ZCSR_RUNTIME_CONFIG_H */
