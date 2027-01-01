/* sample_competitive_3d.c — runtime sample + zcsr_competitive_3d adapter.
 * Reads the competitive 3D domain state, writes it into combat_hud nodes, and
 * asserts both accepted and rejected paths. Headless CTest: runtime_sample_competitive_3d. */
#include "uim_component_manager.h"
#include "uim_templates.h"
#include "zcsr_runtime_config.h"
#include "zcsr_competitive_3d.h"

#include <stdio.h>
#include <string.h>

static int g_fails = 0;
#define CK(label, cond) do { if (!(cond)) { printf("FAIL: %s\n", (label)); g_fails++; } } while (0)

static bool node_instance(UIM_ComponentManager *m, uim_PageId page, const char *key,
                          uim_ComponentInstanceId *out) {
    uim_NodeId node = uim_NODE_INVALID;
    uim_ComponentInstanceInfo info;
    if (uim_node_find_stable_key(m, page, key, &node) != uim_OK) return false;
    if (uim_node_component_get_at(m, node, 0u, &info) != uim_OK) return false;
    *out = info.instance_id;
    return true;
}

static bool set_text(UIM_ComponentManager *m, uim_PageId page, const char *key, const char *text) {
    uim_ComponentInstanceId inst = uim_COMPONENT_INSTANCE_INVALID;
    if (!node_instance(m, page, key, &inst)) return false;
    return uim_component_instance_set_property(m, inst, uim_PROPERTY_TEXT,
                                               uim_value_string(text, strlen(text))) == uim_OK;
}

static bool get_text(UIM_ComponentManager *m, uim_PageId page, const char *key,
                     char *out, size_t cap) {
    uim_ComponentInstanceId inst = uim_COMPONENT_INSTANCE_INVALID;
    uim_Value v;
    if (!out || cap == 0u) return false;
    out[0] = '\0';
    if (!node_instance(m, page, key, &inst)) return false;
    if (uim_component_instance_get_property(m, inst, uim_PROPERTY_TEXT, &v) != uim_OK) return false;
    if (v.type != uim_VALUE_STRING || !v.as.string.data) return false;
    {
        size_t n = v.as.string.size < cap - 1u ? v.as.string.size : cap - 1u;
        memcpy(out, v.as.string.data, n);
        out[n] = '\0';
    }
    return true;
}

static void sync_competitive_to_page(UIM_ComponentManager *m, uim_PageId page,
                                     const zcsr_Competitive3DState *s) {
    char buf[96];
    const zcsr_Competitive3DObjective *obj = zcsr_competitive_3d_objective_get(s, 0u);
    (void)snprintf(buf, sizeof(buf), "BLUE %u : %u RED",
                   (unsigned)s->team_scores[0], (unsigned)(s->team_count > 1u ? s->team_scores[1] : 0u));
    (void)set_text(m, page, "hud.score", buf);
    if (obj && obj->enabled) {
        (void)snprintf(buf, sizeof(buf), "OBJECTIVE: %s %u%%",
                       obj->owner == ZCSR_COMPETITIVE_3D_NO_TEAM ? "Capturing" : "Owned",
                       (unsigned)(obj->progress * 100.0f));
    } else {
        (void)snprintf(buf, sizeof(buf), "OBJECTIVE: Disabled");
    }
    (void)set_text(m, page, "hud.objective", buf);
    (void)snprintf(buf, sizeof(buf), "RESPAWN %.1fs",
                   (double)zcsr_competitive_3d_respawn_remaining(s, 0u, 0u));
    (void)set_text(m, page, "hud.respawn_title", buf);
}

int main(void) {
    UIM_ComponentManager *m = NULL;
    UIM_ComponentManagerConfig cfg;
    uim_Theme theme;
    uim_PageId entry = uim_PAGE_INVALID, hud = uim_PAGE_INVALID;
    const char *key = NULL;
    zcsr_Competitive3DState state;
    char before[96], after[96];

    memset(&cfg, 0, sizeof(cfg));
    cfg.initial_node_capacity = 512u;
    cfg.initial_page_capacity = 16u;
    if (uim_component_manager_create(&cfg, &m) != uim_OK) return 1;
    (void)zcsr_runtime_config_init_theme(&theme, uim_THEME_DARK, 1.0f, 16.0f, ".", NULL, NULL);
    if (uim_template_build_combat(m, uim_TEMPLATE_LANG_EN, theme.mode, &entry) != uim_OK) {
        uim_component_manager_destroy(m);
        return 1;
    }
    CK("entry combat_hud", uim_page_get_key(m, entry, &key) == uim_OK && key &&
                           strcmp(key, "combat_hud") == 0);
    CK("find combat_hud", uim_page_find(m, "combat_hud", &hud) == uim_OK);

    zcsr_competitive_3d_init(&state, 2u, 600.0f, 3.0f, 2.0f);
    sync_competitive_to_page(m, hud, &state);
    CK("score sync", get_text(m, hud, "hud.score", before, sizeof(before)) &&
                     strcmp(before, "BLUE 0 : 0 RED") == 0);

    /* mark_down -> respawn countdown reflected in the HUD, tick -> alive again */
    CK("mark_down", zcsr_competitive_3d_mark_down(&state, 0u, 0u));
    sync_competitive_to_page(m, hud, &state);
    CK("respawn text down", get_text(m, hud, "hud.respawn_title", after, sizeof(after)) &&
                            strcmp(after, "RESPAWN 3.0s") == 0);
    (void)zcsr_competitive_3d_tick(&state, 4.0f);
    CK("respawn restored", zcsr_competitive_3d_member_is_alive(&state, 0u, 0u) &&
                           zcsr_competitive_3d_respawn_remaining(&state, 0u, 0u) == 0.0f);
    sync_competitive_to_page(m, hud, &state);
    CK("respawn text zero", get_text(m, hud, "hud.respawn_title", after, sizeof(after)) &&
                            strcmp(after, "RESPAWN 0.0s") == 0);

    /* score -> HUD score node changes */
    CK("add_score", zcsr_competitive_3d_add_score(&state, 0u, 1u));
    sync_competitive_to_page(m, hud, &state);
    CK("score changed", get_text(m, hud, "hud.score", after, sizeof(after)) &&
                        strcmp(after, "BLUE 1 : 0 RED") == 0 && strcmp(after, before) != 0);

    /* objective enable/update/get -> objective node changes */
    CK("objective enable", zcsr_competitive_3d_objective_enable(&state, 0u, true));
    {
        uint32_t counts[2] = { 1u, 0u };
        const zcsr_Competitive3DObjective *obj = NULL;
        CK("objective update", zcsr_competitive_3d_objective_update(&state, 0u, counts, 2u, 1.0f));
        obj = zcsr_competitive_3d_objective_get(&state, 0u);
        CK("objective progress", obj && obj->progress > 0.0f && obj->capturing == 0u);
    }
    sync_competitive_to_page(m, hud, &state);
    CK("objective text", get_text(m, hud, "hud.objective", after, sizeof(after)) &&
                         strncmp(after, "OBJECTIVE: Capturing", 20) == 0);

    /* invalid team/slot rejected and HUD text unchanged */
    (void)get_text(m, hud, "hud.score", before, sizeof(before));
    CK("invalid mark_down rejected", !zcsr_competitive_3d_mark_down(&state, 2u, 0u));
    CK("invalid slot rejected", !zcsr_competitive_3d_mark_down(&state, 0u, 99u));
    CK("invalid add_score rejected", !zcsr_competitive_3d_add_score(&state, 7u, 5u));
    sync_competitive_to_page(m, hud, &state);
    CK("score unchanged after rejects", get_text(m, hud, "hud.score", after, sizeof(after)) &&
                                        strcmp(before, after) == 0);

    uim_component_manager_destroy(m);
    if (g_fails != 0) {
        printf("runtime_sample_competitive_3d: FAIL (%d)\n", g_fails);
        return 1;
    }
    printf("runtime_sample_competitive_3d: PASS\n");
    return 0;
}
