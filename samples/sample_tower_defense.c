/* sample_tower_defense.c — runtime sample: tower defense 4-page template bound
 * to td_hud / td_build / td_tower / td_result. */
#include "uim_component_manager.h"
#include "uim_templates.h"
#include "zcsr_runtime_config.h"
#include "zcsr_tower_defense.h"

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

static void sync_td_to_page(UIM_ComponentManager *m, uim_PageId hud, uim_PageId tower_page,
                            uim_PageId result, uint32_t gold, uint32_t wave, uint32_t lives,
                            const zcsr_tower_defense_tower *tower, uint32_t earned) {
    char buf[96];
    (void)snprintf(buf, sizeof(buf), "GOLD %u", (unsigned)gold);
    (void)set_text(m, hud, "td.hud.gold", buf);
    (void)snprintf(buf, sizeof(buf), "WAVE %u / 10", (unsigned)wave);
    (void)set_text(m, hud, "td.hud.wave", buf);
    (void)snprintf(buf, sizeof(buf), "LIVES %u / 20", (unsigned)lives);
    (void)set_text(m, hud, "td.hud.lives", buf);
    if (tower) {
        (void)snprintf(buf, sizeof(buf), "Tower Lv.%u", (unsigned)tower->level);
        (void)set_text(m, tower_page, "td.tower.name", buf);
        (void)snprintf(buf, sizeof(buf), "Upgrade  %u", (unsigned)tower->next_upgrade_cost);
        (void)set_text(m, tower_page, "td.tower.upgrade", buf);
    }
    (void)snprintf(buf, sizeof(buf), "Gold earned: %u", (unsigned)earned);
    (void)set_text(m, result, "td.result.gold", buf);
}

int main(void) {
    UIM_ComponentManager *m = NULL;
    UIM_ComponentManagerConfig cfg;
    uim_Theme theme;
    uim_PageId entry = uim_PAGE_INVALID;
    uim_PageId hud = uim_PAGE_INVALID, build = uim_PAGE_INVALID;
    uim_PageId tower_page = uim_PAGE_INVALID, result = uim_PAGE_INVALID;
    const char *key = NULL;
    static const char *expect[4] = { "td_hud", "td_build", "td_tower", "td_result" };
    size_t n = 0u, pages = 0u;
    zcsr_game_two_dimensional_grid grid;
    uint32_t occ[9] = { 0u };
    uint8_t blocked[9] = { 0u, 1u, 0u, 0u, 0u, 0u, 0u, 0u, 0u };
    uint32_t gold = 200u;
    zcsr_tower_defense_tower tower;
    zcsr_tower_defense_wave_schedule sched;
    char before[96], after[96];
    uint32_t refund = 0u;

    memset(&cfg, 0, sizeof(cfg));
    cfg.initial_node_capacity = 512u;
    cfg.initial_page_capacity = 16u;
    if (uim_component_manager_create(&cfg, &m) != uim_OK) return 1;
    (void)zcsr_runtime_config_init_theme(&theme, uim_THEME_DARK, 1.0f, 16.0f, ".", NULL, NULL);
    if (uim_template_build_tower_defense(m, uim_TEMPLATE_LANG_EN, theme.mode, &entry) != uim_OK) {
        uim_component_manager_destroy(m);
        return 1;
    }
    CK("entry td_hud", uim_page_get_key(m, entry, &key) == uim_OK && key && strcmp(key, "td_hud") == 0);
    while (uim_template_tower_defense_page_manifest(n) != NULL) {
        CK("manifest order", n < 4u && strcmp(uim_template_tower_defense_page_manifest(n), expect[n]) == 0);
        n++;
    }
    CK("4 pages", uim_page_count(m, &pages) == uim_OK && pages == 4u);
    CK("pages found", uim_page_find(m, "td_hud", &hud) == uim_OK &&
                      uim_page_find(m, "td_build", &build) == uim_OK &&
                      uim_page_find(m, "td_tower", &tower_page) == uim_OK &&
                      uim_page_find(m, "td_result", &result) == uim_OK);

    /* ---- placement legal / commit / rejections ---- */
    zcsr_game_two_dimensional_grid_initialize(&grid, 3u, 3u, 0.0f, 0.0f, 1.0f, 1.0f);
    CK("bind occupancy", zcsr_game_two_dimensional_grid_bind_occupancy(&grid, occ, 3u, 0u));
    CK("placement legal", zcsr_tower_defense_placement_legal(&grid, blocked, 3u, 0.5f, 0.5f, 50u, gold) ==
                          ZCSR_TD_PLACE_OK);
    CK("placement blocked", zcsr_tower_defense_placement_legal(&grid, blocked, 3u, 1.5f, 0.5f, 50u, gold) ==
                            ZCSR_TD_PLACE_BLOCKED);
    CK("placement outside", zcsr_tower_defense_placement_legal(&grid, blocked, 3u, 9.5f, 9.5f, 50u, gold) ==
                            ZCSR_TD_PLACE_INVALID);
    CK("placement commit", zcsr_tower_defense_placement_commit(&grid, blocked, 3u, 0.5f, 0.5f, 1u, 50u, &gold) ==
                            ZCSR_TD_PLACE_OK && gold == 150u);
    CK("placement occupied", zcsr_tower_defense_placement_commit(&grid, blocked, 3u, 0.5f, 0.5f, 1u, 50u, &gold) ==
                             ZCSR_TD_PLACE_OCCUPIED && gold == 150u);
    gold = 10u;
    CK("placement insufficient gold",
       zcsr_tower_defense_placement_commit(&grid, blocked, 3u, 2.5f, 0.5f, 1u, 50u, &gold) ==
       ZCSR_TD_PLACE_COST && gold == 10u);
    gold = 150u;
    CK("gold text before", get_text(m, hud, "td.hud.gold", before, sizeof(before)) != false);
    sync_td_to_page(m, hud, tower_page, result, gold, 1u, 20u, NULL, 0u);
    CK("gold text synced", get_text(m, hud, "td.hud.gold", after, sizeof(after)) &&
                           strcmp(after, "GOLD 150") == 0);
    CK("build page text", set_text(m, build, "td.build.title", "BUILD TOWER"));

    /* ---- wave schedule ---- */
    zcsr_tower_defense_wave_schedule_initialize(&sched);
    CK("wave add 1", zcsr_tower_defense_wave_schedule_add_wave(&sched, 0.0f, 0.5f, 3u, 1u));
    CK("wave add 2", zcsr_tower_defense_wave_schedule_add_wave(&sched, 0.0f, 0.5f, 2u, 2u));
    CK("wave bad add", !zcsr_tower_defense_wave_schedule_add_wave(&sched, -1.0f, 0.5f, 3u, 1u));
    zcsr_tower_defense_wave_schedule_reset(&sched);
    {
        int guard = 0;
        zcsr_tower_defense_spawn sp;
        while (!zcsr_tower_defense_wave_schedule_is_complete(&sched) && guard < 200) {
            (void)zcsr_tower_defense_wave_schedule_step_seconds(&sched, 0.25f, &sp);
            guard++;
        }
    }
    CK("wave schedule complete", zcsr_tower_defense_wave_schedule_is_complete(&sched) && sched.wave_count == 2u);
    sync_td_to_page(m, hud, tower_page, result, gold, 2u, 20u, NULL, 0u);
    CK("wave text", get_text(m, hud, "td.hud.wave", after, sizeof(after)) &&
                    strcmp(after, "WAVE 2 / 10") == 0);

    /* ---- target policies ---- */
    {
        zcsr_tower_defense_target_candidate cands[3] = {
            { 1u, 0.0f, 0.0f, 0.90f, 10.0f, 8.0f },
            { 2u, 0.0f, 0.0f, 0.30f, 50.0f, 2.0f },
            { 3u, 0.0f, 0.0f, 0.60f, 25.0f, 5.0f }
        };
        uint32_t idx = 99u;
        CK("target first", zcsr_tower_defense_select_target(ZCSR_TD_TARGET_FIRST, cands, 3u, &idx) && idx == 0u);
        CK("target last", zcsr_tower_defense_select_target(ZCSR_TD_TARGET_LAST, cands, 3u, &idx) && idx == 1u);
        CK("target nearest", zcsr_tower_defense_select_target(ZCSR_TD_TARGET_NEAREST, cands, 3u, &idx) && idx == 1u);
        CK("target strongest", zcsr_tower_defense_select_target(ZCSR_TD_TARGET_STRONGEST, cands, 3u, &idx) && idx == 1u);
        CK("target weakest", zcsr_tower_defense_select_target(ZCSR_TD_TARGET_WEAKEST, cands, 3u, &idx) && idx == 0u);
        CK("target empty rejected", !zcsr_tower_defense_select_target(ZCSR_TD_TARGET_FIRST, cands, 0u, &idx));
    }

    /* ---- upgrade / sell ---- */
    tower.kind = 1u;
    tower.level = 1u;
    tower.total_spent = 50u;
    tower.next_upgrade_cost = 40u;
    tower.refund_rate_pct = 50u;
    CK("upgrade", zcsr_tower_defense_tower_upgrade(&tower, &gold) && tower.level == 2u &&
                   gold == 110u && tower.total_spent == 90u);
    sync_td_to_page(m, hud, tower_page, result, gold, 2u, 20u, &tower, gold);
    CK("tower name text", get_text(m, tower_page, "td.tower.name", after, sizeof(after)) &&
                           strcmp(after, "Tower Lv.2") == 0);
    {
        uint32_t gold_before = gold;
        zcsr_tower_defense_tower tower_before;
        gold = 10u;
        tower_before = tower;
        CK("upgrade insufficient rejected", !zcsr_tower_defense_tower_upgrade(&tower, &gold) &&
                                            gold == 10u && tower.level == tower_before.level &&
                                            tower.total_spent == tower_before.total_spent);
        gold = gold_before;
    }
    CK("sell refund", zcsr_tower_defense_tower_sell_refund(&tower) == 45u);
    CK("sell", zcsr_tower_defense_tower_sell(&tower, &gold, &refund) && refund == 45u &&
                gold == 155u && tower.level == 0u);
    CK("double sell rejected", !zcsr_tower_defense_tower_sell(&tower, &gold, &refund) && gold == 155u);
    sync_td_to_page(m, hud, tower_page, result, gold, 2u, 20u, &tower, gold);
    CK("result gold text", get_text(m, result, "td.result.gold", after, sizeof(after)) &&
                            strcmp(after, "Gold earned: 155") == 0);

    uim_component_manager_destroy(m);
    if (g_fails != 0) {
        printf("runtime_sample_tower_defense: FAIL (%d)\n", g_fails);
        return 1;
    }
    printf("runtime_sample_tower_defense: PASS\n");
    return 0;
}
