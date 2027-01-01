/* sample_anime_open_world.c — runtime sample + open-world tools adapter.
 * Binds quest / dialogue / inventory / party / interaction state to anime_main,
 * anime_inventory and anime_party pages and asserts accepted + rejected paths. */
#include "uim_component_manager.h"
#include "uim_templates.h"
#include "zcsr_runtime_config.h"
#include "zcsr_open_world_quest.h"
#include "zcsr_open_world_dialogue.h"
#include "zcsr_open_world_inventory.h"
#include "zcsr_open_world_party.h"
#include "zcsr_open_world_interaction.h"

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

static void sync_quest_to_page(UIM_ComponentManager *m, uim_PageId page,
                               const zcsr_QuestLog *log, uint32_t quest_id) {
    const zcsr_QuestDef *q = zcsr_open_world_quest_find(log, quest_id);
    char buf[128];
    if (!q) return;
    (void)snprintf(buf, sizeof(buf), "Quest %u state %d done_mask %u/%u",
                   (unsigned)q->quest_id, (int)q->state, (unsigned)q->done_mask,
                   (unsigned)q->step_count);
    (void)set_text(m, page, "anime.quest.text", buf);
}

static void sync_dialogue_to_page(UIM_ComponentManager *m, uim_PageId page,
                                  const zcsr_DialogueRunner *r) {
    char buf[96];
    (void)snprintf(buf, sizeof(buf), "Dialogue node %u active %d options %u",
                   (unsigned)r->current_node, (int)r->active,
                   (unsigned)zcsr_open_world_dialogue_available_options(r));
    (void)set_text(m, page, "anime.dialogue.text", buf);
}

static void sync_inventory_to_page(UIM_ComponentManager *m, uim_PageId page,
                                   const zcsr_Inventory *inv) {
    char buf[96], key[32];
    uint32_t i;
    for (i = 0u; i < 4u; ++i) {
        const zcsr_InventorySlot *s = &inv->slots[i];
        if (i < inv->slot_count && s->item_id != 0u)
            (void)snprintf(buf, sizeof(buf), "Item %u x%u", (unsigned)s->item_id, (unsigned)s->count);
        else
            (void)snprintf(buf, sizeof(buf), "Empty");
        (void)snprintf(key, sizeof(key), "inv.cell.%u.label", (unsigned)(i + 1u));
        (void)set_text(m, page, key, buf);
    }
    (void)snprintf(buf, sizeof(buf), "Item 42 x%u",
                   (unsigned)zcsr_open_world_inventory_count(inv, 42u));
    (void)set_text(m, page, "inv.detail.title", buf);
}

static void sync_party_to_page(UIM_ComponentManager *m, uim_PageId page, const zcsr_Party *p) {
    char buf[64], key[48];
    uint32_t i, active = zcsr_open_world_party_active(p);
    for (i = 0u; i < 4u; ++i) {
        uint32_t id = i < p->count ? p->members[i] : 0u;
        if (id == 0u) (void)snprintf(buf, sizeof(buf), "Char -");
        else (void)snprintf(buf, sizeof(buf), "Char %u%s", (unsigned)id,
                            id == active ? " *" : "");
        (void)snprintf(key, sizeof(key), "party2.card.%u.name", (unsigned)(i + 1u));
        (void)set_text(m, page, key, buf);
    }
}

int main(void) {
    UIM_ComponentManager *m = NULL;
    UIM_ComponentManagerConfig cfg;
    uim_Theme theme;
    uim_PageId entry = uim_PAGE_INVALID, main_page = uim_PAGE_INVALID;
    uim_PageId inv_page = uim_PAGE_INVALID, party_page = uim_PAGE_INVALID;
    const char *key = NULL;
    char before[160], after[160];

    memset(&cfg, 0, sizeof(cfg));
    cfg.initial_node_capacity = 512u;
    cfg.initial_page_capacity = 16u;
    if (uim_component_manager_create(&cfg, &m) != uim_OK) return 1;
    (void)zcsr_runtime_config_init_theme(&theme, uim_THEME_LIGHT, 1.0f, 16.0f, ".", NULL, NULL);
    if (uim_template_build_anime(m, uim_TEMPLATE_LANG_ZH, theme.mode, &entry) != uim_OK) {
        uim_component_manager_destroy(m);
        return 1;
    }
    CK("entry anime_main", uim_page_get_key(m, entry, &key) == uim_OK && key &&
                           strcmp(key, "anime_main") == 0);
    CK("pages found", uim_page_find(m, "anime_main", &main_page) == uim_OK &&
                      uim_page_find(m, "anime_inventory", &inv_page) == uim_OK &&
                      uim_page_find(m, "anime_party", &party_page) == uim_OK);

    /* ---- quest ---- */
    {
        zcsr_QuestLog log;
        zcsr_open_world_quest_init(&log);
        CK("quest add", zcsr_open_world_quest_add(&log, 101u, NULL, 0u, 2u));
        zcsr_open_world_quest_refresh(&log);
        CK("quest accept", zcsr_open_world_quest_accept(&log, 101u));
        sync_quest_to_page(m, main_page, &log, 101u);
        CK("quest text active", get_text(m, main_page, "anime.quest.text", before, sizeof(before)) &&
                                strstr(before, "state 2") != NULL);
        CK("quest step 0", zcsr_open_world_quest_complete_step(&log, 101u, 0u));
        CK("quest bad step", !zcsr_open_world_quest_complete_step(&log, 101u, 0u));
        CK("quest step 1", zcsr_open_world_quest_complete_step(&log, 101u, 1u));
        CK("quest submit", zcsr_open_world_quest_submit(&log, 101u));
        sync_quest_to_page(m, main_page, &log, 101u);
        CK("quest text completed", get_text(m, main_page, "anime.quest.text", after, sizeof(after)) &&
                                   strstr(after, "state 4") != NULL && strcmp(before, after) != 0);
        CK("quest double submit rejected", !zcsr_open_world_quest_submit(&log, 101u));
    }

    /* ---- dialogue ---- */
    {
        zcsr_DialogueRunner r;
        zcsr_open_world_dialogue_init(&r, NULL, NULL, NULL);
        CK("dialogue add node 1", zcsr_open_world_dialogue_add_node(&r, 1u, 0u, 0u));
        CK("dialogue add node 2", zcsr_open_world_dialogue_add_node(&r, 2u, 0u, 0u));
        CK("dialogue add option", zcsr_open_world_dialogue_add_option(&r, 1u, 1u, 2u, 0u, 0u));
        CK("dialogue duplicate node rejected", !zcsr_open_world_dialogue_add_node(&r, 1u, 0u, 0u));
        CK("dialogue start", zcsr_open_world_dialogue_start(&r, 1u));
        sync_dialogue_to_page(m, main_page, &r);
        CK("dialogue text node 1", get_text(m, main_page, "anime.dialogue.text", before, sizeof(before)) &&
                                   strstr(before, "node 1") != NULL);
        CK("dialogue available 1", zcsr_open_world_dialogue_available_options(&r) == 1u);
        CK("dialogue bad option rejected", !zcsr_open_world_dialogue_choose(&r, 9u));
        CK("dialogue choose", zcsr_open_world_dialogue_choose(&r, 0u) && r.current_node == 2u);
        sync_dialogue_to_page(m, main_page, &r);
        CK("dialogue text node 2", get_text(m, main_page, "anime.dialogue.text", after, sizeof(after)) &&
                                   strstr(after, "node 2") != NULL && strcmp(before, after) != 0);
        CK("dialogue continue ends", zcsr_open_world_dialogue_continue(&r) && r.finished && !r.active);
    }

    /* ---- inventory ---- */
    {
        zcsr_Inventory inv;
        uint32_t new_idx = 0u;
        zcsr_open_world_inventory_init(&inv, 8u);
        CK("inventory add", zcsr_open_world_inventory_add(&inv, 42u, 5u, 10u) == ZCSR_OW_INVENTORY_OK);
        CK("inventory count", zcsr_open_world_inventory_count(&inv, 42u) == 5u);
        sync_inventory_to_page(m, inv_page, &inv);
        CK("inventory cell text", get_text(m, inv_page, "inv.cell.1.label", before, sizeof(before)) &&
                                  strcmp(before, "Item 42 x5") == 0);
        CK("inventory split", zcsr_open_world_inventory_split(&inv, 0u, 2u, &new_idx) == ZCSR_OW_INVENTORY_OK);
        CK("inventory split count", zcsr_open_world_inventory_count(&inv, 42u) == 5u);
        sync_inventory_to_page(m, inv_page, &inv);
        CK("inventory cell text split", get_text(m, inv_page, "inv.cell.1.label", after, sizeof(after)) &&
                                        strcmp(after, "Item 42 x3") == 0);
        CK("inventory merge", zcsr_open_world_inventory_merge(&inv, new_idx, 0u) == ZCSR_OW_INVENTORY_OK &&
                              zcsr_open_world_inventory_count(&inv, 42u) == 5u);
        CK("inventory bad remove rejected",
           zcsr_open_world_inventory_remove(&inv, 999u, 1u) != ZCSR_OW_INVENTORY_OK &&
           zcsr_open_world_inventory_count(&inv, 42u) == 5u);
    }

    /* ---- party ---- */
    {
        zcsr_Party p;
        zcsr_open_world_party_init(&p);
        CK("party add 1", zcsr_open_world_party_add(&p, 1u));
        CK("party add 2", zcsr_open_world_party_add(&p, 2u));
        sync_party_to_page(m, party_page, &p);
        CK("party marker 1", get_text(m, party_page, "party2.card.1.name", before, sizeof(before)) &&
                             strstr(before, "Char 1 *") != NULL);
        CK("party set active 2", zcsr_open_world_party_set_active(&p, 2u) &&
                                 zcsr_open_world_party_active(&p) == 2u);
        sync_party_to_page(m, party_page, &p);
        CK("party marker 2", get_text(m, party_page, "party2.card.2.name", after, sizeof(after)) &&
                             strstr(after, "Char 2 *") != NULL && strcmp(before, after) != 0);
        CK("party switch next", zcsr_open_world_party_switch_next(&p) &&
                                zcsr_open_world_party_active(&p) == 1u);
        CK("party bad member rejected", !zcsr_open_world_party_set_active(&p, 99u) &&
                                        !zcsr_open_world_party_add(&p, 0u));
    }

    /* ---- interaction ---- */
    {
        zcsr_InteractionObject objs[2] = {
            { 7u, 70u, 5.0f, 0.0f, 0.0f },
            { 8u, 80u, 50.0f, 0.0f, 0.0f }
        };
        uint32_t out[4] = { 0u, 0u, 0u, 0u };
        uint32_t n = zcsr_open_world_interaction_query(objs, 2u, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f,
                                                       10.0f, -1.0f, out, 4u);
        CK("interaction near", n == 1u && out[0] == 0u);
        n = zcsr_open_world_interaction_query(objs, 2u, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f,
                                              1.0f, -1.0f, out, 4u);
        CK("interaction out of range", n == 0u);
    }

    uim_component_manager_destroy(m);
    if (g_fails != 0) {
        printf("runtime_sample_anime_open_world: FAIL (%d)\n", g_fails);
        return 1;
    }
    printf("runtime_sample_anime_open_world: PASS\n");
    return 0;
}
