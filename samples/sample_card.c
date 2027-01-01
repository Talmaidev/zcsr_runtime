/* sample_card.c — runtime sample + zcsr_card adapter.
 * Drives card domain state, drag-and-drop from board.card.5 to board.slot.1 via
 * uim_template_card_drag_targets/uim_drag_drop, commits placement through
 * zcsr_card_can_play + zcsr_card_commit_placement and syncs nodes back. */
#include "uim_component_manager.h"
#include "uim_templates.h"
#include "uim_drag_drop.h"
#include "zcsr_runtime_config.h"
#include "zcsr_card.h"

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

static uint32_t zone_count(const zcsr_CardContext *ctx, zcsr_card_zone_id id) {
    const zcsr_CardZone *z = NULL;
    if (zcsr_card_zone_find(ctx, id, &z) != ZCSR_CARD_OK || !z) return 0u;
    return z->count;
}

static uint32_t zone_def_at(const zcsr_CardContext *ctx, zcsr_card_zone_id id, uint32_t index) {
    const zcsr_CardZone *z = NULL;
    const zcsr_Card *c = NULL;
    if (zcsr_card_zone_find(ctx, id, &z) != ZCSR_CARD_OK || !z || index >= z->count) return 0u;
    if (zcsr_card_find(ctx, z->uids[index], &c) != ZCSR_CARD_OK || !c) return 0u;
    return c->definition_id;
}

static void sync_card_to_page(UIM_ComponentManager *m, uim_PageId page,
                              const zcsr_CardContext *ctx,
                              zcsr_card_zone_id deck, zcsr_card_zone_id hand,
                              zcsr_card_zone_id discard, zcsr_card_zone_id board) {
    char buf[96], key[48];
    uint32_t i;
    for (i = 0u; i < 4u; ++i) {
        uint32_t def = zone_def_at(ctx, board, i);
        if (def != 0u) (void)snprintf(buf, sizeof(buf), "Card %u", (unsigned)def);
        else (void)snprintf(buf, sizeof(buf), "Empty");
        (void)snprintf(key, sizeof(key), "board.slot.%u.name", (unsigned)(i + 1u));
        (void)set_text(m, page, key, buf);
    }
    for (i = 0u; i < 5u; ++i) {
        uint32_t def = zone_def_at(ctx, hand, i);
        if (def != 0u) (void)snprintf(buf, sizeof(buf), "Card %u", (unsigned)def);
        else (void)snprintf(buf, sizeof(buf), "Empty");
        (void)snprintf(key, sizeof(key), "board.card.%u.name", (unsigned)(i + 1u));
        (void)set_text(m, page, key, buf);
    }
    (void)snprintf(buf, sizeof(buf), "Deck %u   Graveyard %u",
                   (unsigned)zone_count(ctx, deck), (unsigned)zone_count(ctx, discard));
    (void)set_text(m, page, "board.deck", buf);
    (void)snprintf(buf, sizeof(buf), "TURN %u", (unsigned)ctx->state.turn_number);
    (void)set_text(m, page, "board.turn", buf);
}

int main(void) {
    UIM_ComponentManager *m = NULL;
    UIM_ComponentManagerConfig cfg;
    uim_Theme theme;
    uim_PageId entry = uim_PAGE_INVALID, page = uim_PAGE_INVALID;
    const char *key = NULL;
    zcsr_CardContext ctx;
    zcsr_card_zone_id deck = 0u, hand = 0u, discard = 0u, board = 0u;
    zcsr_card_uid uids[12];
    uim_DropTarget targets[9];
    size_t n_targets = 0u;
    uim_NodeInfo card_node, slot_node;
    uim_DragDrop dd;
    float cx, cy, sx, sy;
    char before[96], after[96];
    uint32_t i, board_before, hand_before, deck_before;
    zcsr_card_uid top = 0u;
    uint32_t mana_before;

    memset(&cfg, 0, sizeof(cfg));
    cfg.initial_node_capacity = 512u;
    cfg.initial_page_capacity = 16u;
    if (uim_component_manager_create(&cfg, &m) != uim_OK) return 1;
    (void)zcsr_runtime_config_init_theme(&theme, uim_THEME_DARK, 1.0f, 16.0f, ".", NULL, NULL);
    if (uim_template_build_card(m, uim_TEMPLATE_LANG_EN, theme.mode, &entry) != uim_OK) {
        uim_component_manager_destroy(m);
        return 1;
    }
    CK("entry card_board", uim_page_get_key(m, entry, &key) == uim_OK && key &&
                           strcmp(key, "card_board") == 0);
    CK("find card_board", uim_page_find(m, "card_board", &page) == uim_OK);

    zcsr_card_context_init(&ctx, 2u, 42u);
    CK("zone deck", zcsr_card_zone_create(&ctx, ZCSR_CARD_ZONE_DECK, 0u, &deck) == ZCSR_CARD_OK);
    CK("zone hand", zcsr_card_zone_create(&ctx, ZCSR_CARD_ZONE_HAND, 0u, &hand) == ZCSR_CARD_OK);
    CK("zone discard", zcsr_card_zone_create(&ctx, ZCSR_CARD_ZONE_DISCARD, 0u, &discard) == ZCSR_CARD_OK);
    CK("zone board", zcsr_card_zone_create(&ctx, ZCSR_CARD_ZONE_BOARD, 0u, &board) == ZCSR_CARD_OK);
    for (i = 0u; i < 10u; ++i) {
        CK("card create", zcsr_card_create(&ctx, (zcsr_card_definition_id)(i + 1u), 0u, 1u, &uids[i]) == ZCSR_CARD_OK);
        CK("card to deck", zcsr_card_move(&ctx, uids[i], deck) == ZCSR_CARD_OK);
    }
    {
        zcsr_card_uid drawn[5];
        uint32_t drawn_count = 0u;
        CK("draw 5", zcsr_card_draw(&ctx, deck, hand, 5u, drawn, 5u, &drawn_count) == ZCSR_CARD_OK &&
                     drawn_count == 5u && zone_count(&ctx, hand) == 5u);
    }
    zcsr_card_set_phase(&ctx, 1u);
    zcsr_card_set_mana(&ctx, 0u, 10u);
    CK("initial slot1 name", get_text(m, page, "board.slot.1.name", before, sizeof(before)) &&
                             strcmp(before, "Flame Imp") == 0);
    sync_card_to_page(m, page, &ctx, deck, hand, discard, board);
    CK("initial deck text", get_text(m, page, "board.deck", after, sizeof(after)) &&
                            strcmp(after, "Deck 5   Graveyard 0") == 0);

    /* ---- drag card 5 onto slot 1 ---- */
    CK("drag targets", uim_template_card_drag_targets(m, page, targets, 9u, &n_targets) == uim_OK &&
                       n_targets == 9u);
    CK("card node", uim_node_find_stable_key(m, page, "board.card.5", &card_node.id) == uim_OK &&
                    uim_node_get(m, card_node.id, &card_node) == uim_OK);
    CK("slot node", uim_node_find_stable_key(m, page, "board.slot.1", &slot_node.id) == uim_OK &&
                    uim_node_get(m, slot_node.id, &slot_node) == uim_OK);
    cx = card_node.local_rect.x + card_node.local_rect.width * 0.5f;
    cy = card_node.local_rect.y + card_node.local_rect.height * 0.5f;
    sx = slot_node.local_rect.x + slot_node.local_rect.width * 0.5f;
    sy = slot_node.local_rect.y + slot_node.local_rect.height * 0.5f;
    CK("drag init", uim_drag_drop_init(&dd, 4.0f) == uim_OK);
    CK("drag begin", uim_drag_drop_begin(&dd, 15u, cx, cy, 106.0f, 150.0f, 0.0f, 0.0f) == uim_OK);
    CK("drag move", uim_drag_drop_move(&dd, sx, sy, targets, n_targets) == uim_OK);
    CK("drag end", uim_drag_drop_end(&dd, sx, sy, targets, n_targets) == uim_OK);
    CK("drag accepted", dd.result.accepted && dd.result.target_id == 1u &&
                        dd.result.snapped_rect.x == slot_node.local_rect.x &&
                        dd.result.snapped_rect.y == slot_node.local_rect.y &&
                        dd.result.reason == UIM_DROP_OK);

    /* ---- can_play + commit_placement + sync ---- */
    CK("top card", zcsr_card_top_card(&ctx, hand, &top) == ZCSR_CARD_OK && top != 0u);
    CK("can play", zcsr_card_can_play(&ctx, top, 0u, 1u, board) == ZCSR_CARD_OK);
    board_before = zone_count(&ctx, board);
    mana_before = ctx.state.mana[0];
    CK("commit placement", zcsr_card_commit_placement(&ctx, top, 0u, 1u, board) == ZCSR_CARD_OK);
    CK("board grew", zone_count(&ctx, board) == board_before + 1u &&
                     ctx.state.mana[0] == mana_before - 1u);
    sync_card_to_page(m, page, &ctx, deck, hand, discard, board);
    CK("slot1 name updated", get_text(m, page, "board.slot.1.name", after, sizeof(after)) &&
                             strcmp(before, after) != 0 && strncmp(after, "Card ", 5) == 0);
    CK("deck text updated", get_text(m, page, "board.deck", after, sizeof(after)) &&
                            strcmp(after, "Deck 5   Graveyard 0") == 0);

    /* ---- insufficient mana rejected, state unchanged ---- */
    zcsr_card_set_mana(&ctx, 0u, 0u);
    CK("top card 2", zcsr_card_top_card(&ctx, hand, &top) == ZCSR_CARD_OK && top != 0u);
    board_before = zone_count(&ctx, board);
    hand_before = zone_count(&ctx, hand);
    CK("can_play rejected", zcsr_card_can_play(&ctx, top, 0u, 1u, board) != ZCSR_CARD_OK);
    CK("commit rejected", zcsr_card_commit_placement(&ctx, top, 0u, 1u, board) == ZCSR_CARD_ERR_RULE);
    CK("state unchanged on reject", zone_count(&ctx, board) == board_before &&
                                    zone_count(&ctx, hand) == hand_before &&
                                    ctx.state.mana[0] == 0u);

    /* ---- cancelled drag + drop on empty space do not change state ---- */
    zcsr_card_set_mana(&ctx, 0u, 10u);
    deck_before = zone_count(&ctx, deck);
    CK("cancel begin", uim_drag_drop_begin(&dd, 15u, cx, cy, 106.0f, 150.0f, 0.0f, 0.0f) == uim_OK);
    CK("cancel", uim_drag_drop_cancel(&dd) == uim_OK && dd.result.reason == UIM_DROP_CANCELLED);
    CK("cancel end rejected", uim_drag_drop_end(&dd, sx, sy, targets, n_targets) != uim_OK);
    CK("state unchanged on cancel", zone_count(&ctx, hand) == hand_before &&
                                    zone_count(&ctx, board) == board_before &&
                                    zone_count(&ctx, deck) == deck_before);
    CK("illegal drop begin", uim_drag_drop_begin(&dd, 15u, cx, cy, 106.0f, 150.0f, 0.0f, 0.0f) == uim_OK);
    CK("illegal drop move", uim_drag_drop_move(&dd, 5.0f, 5.0f, targets, n_targets) == uim_OK);
    CK("illegal drop rejected", uim_drag_drop_end(&dd, 5.0f, 5.0f, targets, n_targets) == uim_ERR_NOT_FOUND &&
                                !dd.result.accepted && dd.result.reason == UIM_DROP_NO_TARGET);
    CK("state unchanged on illegal drop", zone_count(&ctx, hand) == hand_before &&
                                          zone_count(&ctx, board) == board_before);

    uim_component_manager_destroy(m);
    if (g_fails != 0) {
        printf("runtime_sample_card: FAIL (%d)\n", g_fails);
        return 1;
    }
    printf("runtime_sample_card: PASS\n");
    return 0;
}
