/* Headless hot-reload transaction test (runtime session side).
 *
 * Exercises the single atomic reload commit contract the player host drives:
 *  - a stale expected revision returns CONFLICT and leaves every field untouched;
 *  - a live revision commits ACCEPTED, advances the revision exactly once, swaps
 *    the authoritative manager and marks the external-reload requested flag;
 *  - a validation/staging failure returns REJECTED and leaves the manager /
 *    page / handles / revision / reload_requested untouched;
 *  - the retired previous manager is released once through the retire callback
 *    after drain_fence.
 *
 * The Host (player) owns the ComponentManager / layout document / view swap;
 * this test drives the session transaction only, with no window / GL surface.
 * 中文：无头热重载事务测试（runtime session 侧）。覆盖单入口原子提交契约：陈旧 revision 返回
 * CONFLICT 且逐字段不变；当前 revision 提交 ACCEPTED、revision 恰 +1、换绑 manager 并置外部重载
 * 通知；校验/暂存失败返回 REJECTED 且 manager/页/句柄/revision/通知标志不变；旧 manager 退役后经
 * 回调在 drain_fence 释放一次。Host 侧 manager/文档/view 切换由 player 持有，本测试只驱动 session
 * 事务，不开窗口/GL 表面。
 */
#include "zcsr_runtime_shell.h"
#include "uim_runtime_session.h"
#include "uim_component_manager.h"
#include "uim_component_registry.h"
#include "uim_edit_channel.h"

#include <stdio.h>
#include <string.h>

#define CHECK(cond, msg)                                                     \
    do {                                                                     \
        if (!(cond)) {                                                       \
            printf("FAIL: %s\n", (msg));                                     \
            ++failures;                                                      \
        }                                                                    \
    } while (0)

static int failures = 0;
static int g_manager_freed;

static void retire_manager_cb(void *resource, void *user) {
    (void)user;
    if (resource != NULL) {
        ++g_manager_freed;
        uim_component_manager_destroy((UIM_ComponentManager *)resource);
    }
}

static uim_Result make_manager(const char *stable_key,
                               UIM_ComponentManager **out_mgr,
                               uim_PageId *out_page, uim_NodeId *out_root) {
    UIM_ComponentManagerConfig config;
    UIM_ComponentManager *mgr = NULL;
    uim_PageId page = uim_PAGE_INVALID;
    uim_NodeId root = uim_NODE_INVALID;
    uim_Result rc;
    uim_NodeDesc desc;

    memset(&config, 0, sizeof(config));
    rc = uim_component_manager_create(&config, &mgr);
    if (rc != uim_OK) return rc;
    rc = uim_page_create(mgr, "main", &page);
    if (rc != uim_OK) goto fail;

    memset(&desc, 0, sizeof(desc));
    desc.stable_key = stable_key;
    desc.page_id = page;
    desc.component_id = uim_COMPONENT_LABEL;
    desc.local_rect = (uim_Rect){ 0.0f, 0.0f, 200.0f, 40.0f };
    desc.visible = true;
    desc.enabled = true;
    rc = uim_node_create(mgr, &desc, &root);
    if (rc != uim_OK) goto fail;

    *out_mgr = mgr; *out_page = page; *out_root = root;
    return uim_OK;
fail:
    uim_component_manager_destroy(mgr);
    return rc;
}

int main(void) {
    UIM_RuntimeSession *s = NULL;
    UIM_ComponentManager *mgr_a = NULL, *mgr_b = NULL, *mgr_c = NULL;
    uim_PageId page_a = uim_PAGE_INVALID, page_b = uim_PAGE_INVALID, page_c = uim_PAGE_INVALID;
    uim_NodeId root_a = uim_NODE_INVALID, root_b = uim_NODE_INVALID, root_c = uim_NODE_INVALID;
    uim_Ack ack;
    uim_Result rc;
    uim_Handle handle;
    uint64_t rev0, rev1;

    CHECK(make_manager("panel.a", &mgr_a, &page_a, &root_a) == uim_OK,
          "build v1 manager (panel.a)");
    if (mgr_a == NULL) goto done;

    s = zcsr_runtime_shell_session_open("reload-doc", (struct UIM_ComponentManager *)mgr_a,
                                        7u, NULL);
    CHECK(s != NULL, "open reload-doc session");
    if (s == NULL) goto done;
    (void)uim_runtime_session_reload_set_retire_release(s, retire_manager_cb, NULL);
    (void)uim_runtime_session_instantiate_page(s, page_a);

    rev0 = uim_runtime_session_layout_revision(s);
    CHECK(rev0 == 7u, "initial layout revision kept");

    CHECK(make_manager("panel.b", &mgr_b, &page_b, &root_b) == uim_OK,
          "build v2 manager (panel.b)");
    if (mgr_b == NULL) goto done;

    /* ---- Stale expected revision: CONFLICT, zero state change. ---- */
    rc = uim_runtime_session_reload_commit(s, rev0 - 1u, mgr_b, page_b, root_b, &ack);
    CHECK(rc == uim_OK && ack.status == uim_ACK_CONFLICT, "stale commit reports CONFLICT");
    CHECK(uim_runtime_session_layout_revision(s) == rev0, "conflict keeps old revision");
    CHECK(uim_runtime_session_manager(s) == mgr_a, "conflict keeps old manager");
    CHECK(uim_runtime_session_find_handle(s, "panel.a", &handle) == uim_OK,
          "old node still resolves after conflict");
    CHECK(!uim_runtime_session_external_reload_requested(s),
          "external reload flag still clear after conflict");

    /* ---- Live revision: ACCEPTED, revision +1, old manager retired. ---- */
    rc = uim_runtime_session_reload_commit(s, rev0, mgr_b, page_b, root_b, &ack);
    CHECK(rc == uim_OK && ack.status == uim_ACK_ACCEPTED, "live commit accepted");
    rev1 = uim_runtime_session_layout_revision(s);
    CHECK(rev1 == rev0 + 1u, "revision advanced exactly once after commit");
    CHECK(uim_runtime_session_manager(s) == mgr_b, "manager swapped to v2");
    CHECK(uim_runtime_session_find_handle(s, "panel.b", &handle) == uim_OK,
          "v2 node resolves after commit");
    CHECK(uim_runtime_session_find_handle(s, "panel.a", &handle) == uim_ERR_NOT_FOUND,
          "v1 node gone after commit");
    CHECK(uim_runtime_session_external_reload_requested(s),
          "external reload requested flag set after commit");

    /* Drain the fence queue: retired mgr_a is released exactly once. */
    (void)uim_runtime_session_reload_drain_fence(s);
    CHECK(g_manager_freed == 1, "old v1 manager released once after drain");

    /* ---- Validation failure: REJECTED, state unchanged field by field. ---- */
    CHECK(make_manager("panel.c", &mgr_c, &page_c, &root_c) == uim_OK,
          "build v3 manager (panel.c)");
    if (mgr_c == NULL) goto done;
    /* Invalid page id forces the rebind pre-flight to reject. */
    rc = uim_runtime_session_reload_commit(s, rev1, mgr_c, uim_PAGE_INVALID, root_c, &ack);
    CHECK(rc == uim_OK && ack.status == uim_ACK_REJECTED, "bad-page commit reports REJECTED");
    CHECK(uim_runtime_session_layout_revision(s) == rev1, "rejected keeps revision");
    CHECK(uim_runtime_session_manager(s) == mgr_b, "rejected keeps v2 manager");
    CHECK(uim_runtime_session_find_handle(s, "panel.b", &handle) == uim_OK,
          "v2 node still resolves after rejection");
    CHECK(uim_runtime_session_external_reload_requested(s),
          "external reload flag unchanged after rejection");

    zcsr_runtime_shell_session_close("reload-doc");
    /* mgr_a was freed by the retire callback; mgr_b is the current borrowed manager,
     * mgr_c was never committed. */
    uim_component_manager_destroy(mgr_b);
    mgr_b = NULL;
    uim_component_manager_destroy(mgr_c);
    mgr_c = NULL;
    mgr_a = NULL;

done:
    zcsr_runtime_shell_shutdown_all_sessions();
    if (mgr_b != NULL) uim_component_manager_destroy(mgr_b);
    if (mgr_c != NULL) uim_component_manager_destroy(mgr_c);

    if (failures == 0) {
        printf("runtime_shell_reload: PASS atomic commit CONFLICT/ACCEPTED/REJECTED guards\n");
        return 0;
    }
    printf("runtime_shell_reload: %d failure(s)\n", failures);
    return 1;
}
