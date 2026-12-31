/* sample_tower_defense.c — runtime sample: tower defense 4-page template bound
 * to td_hud / td_build / td_tower / td_result. */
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
    size_t pages = 0u, i, n = 0u;
    static const char *expect[4] = { "td_hud", "td_build", "td_tower", "td_result" };
    cfg.initial_node_capacity = 512u;
    cfg.initial_page_capacity = 16u;
    if (uim_component_manager_create(&cfg, &m) != uim_OK) return 1;
    (void)zcsr_runtime_config_init_theme(&theme, uim_THEME_DARK, 1.0f, 16.0f, ".", NULL, NULL);
    if (uim_template_build_tower_defense(m, uim_TEMPLATE_LANG_EN, theme.mode, &entry) != uim_OK) { uim_component_manager_destroy(m); return 1; }
    if (uim_page_get_key(m, entry, &key) != uim_OK || !key || strcmp(key, "td_hud") != 0) { uim_component_manager_destroy(m); return 1; }
    while (uim_template_tower_defense_page_manifest(n) != NULL) {
        if (n >= 4u || strcmp(uim_template_tower_defense_page_manifest(n), expect[n]) != 0) { uim_component_manager_destroy(m); return 1; }
        n++;
    }
    if (uim_page_count(m, &pages) != uim_OK || pages != 4u) { uim_component_manager_destroy(m); return 1; }
    uim_component_manager_destroy(m);
    printf("runtime_sample_tower_defense: PASS\n");
    return 0;
}
