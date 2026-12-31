/* sample_competitive_3d.c — runtime sample: competitive 3D HUD template. */
#include "uim_component_manager.h"
#include "uim_templates.h"
#include "zcsr_runtime_config.h"

#include <stdio.h>
#include <string.h>
int main(void) {
    UIM_ComponentManager *m = NULL;
    UIM_ComponentManagerConfig cfg;
    uim_Theme theme;
    uim_PageId entry = uim_PAGE_INVALID;
    const char *key = NULL;
    uim_TemplateLang lang = uim_TEMPLATE_LANG_EN;
    cfg.initial_node_capacity = 512u;
    cfg.initial_page_capacity = 16u;
    if (uim_component_manager_create(&cfg, &m) != uim_OK) return 1;
    (void)zcsr_runtime_config_init_theme(&theme, uim_THEME_DARK, 1.0f, 16.0f, ".", NULL, NULL);
    if (uim_template_build_combat(m, lang, theme.mode, &entry) != uim_OK) { uim_component_manager_destroy(m); return 1; }
    if (uim_page_get_key(m, entry, &key) != uim_OK || !key || strcmp(key, "combat_hud") != 0) { uim_component_manager_destroy(m); return 1; }
    uim_component_manager_destroy(m);
    printf("runtime_sample_competitive_3d: PASS\n");
    return 0;
}
