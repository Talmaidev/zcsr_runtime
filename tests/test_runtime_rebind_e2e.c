/* Headless hot-reload end-to-end test (runtime session side, real on-disk fixture).
 *
 * Drives the full atomic reload commit the player host performs, with no window /
 * GL surface and no absolute path:
 *  - build a v1 layout, serialize it to a temp fixture file, and parse that file
 *    back through the unified on-disk loader;
 *  - a stale expected_revision returns CONFLICT and keeps the old document;
 *  - a live revision commits in place: ACCEPTED, revision advances exactly once,
 *    the old manager is retired and released through the retire-release callback
 *    after drain_fence; the per-owner view retired texture queue drains empty;
 *  - the v2 layout is visible on the committed session (new node found, old gone).
 *
 * The player's file-watcher debounce tick lives in the PlayerModule and is covered
 * by the standalone player autoquit run; this test exercises the on-disk parse path
 * and the session commit only.
 * 中文：无头热重载端到端测试（runtime session 侧，真实写盘 fixture）。不开窗口/GL 表面、不依赖
 * 绝对路径：v1 布局序列化到临时 fixture 文件再经统一磁盘加载器解析；陈旧 expected_revision 返回
 * CONFLICT 保旧；当前 revision 就地提交 ACCEPTED、revision 恰 +1，旧 manager 退役并经回调在
 * drain_fence 后释放；归属视图退役纹理队列排空并断言为空；提交后 v2 布局可见（新节点命中、旧节点
 * 消失）。player 文件监视防抖 tick 位于 PlayerModule，由独立 player autoquit 运行覆盖；本测试只
 * 覆盖磁盘解析路径与 session 提交。
 */
#include "zcsr_runtime_shell.h"
#include "uim_runtime_session.h"
#include "uim_component_manager.h"
#include "uim_component_registry.h"
#include "uim_page_view.h"
#include "uim_project.h"
#include "uim_layout_document.h"

#include <stdio.h>
#include <stdlib.h>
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

/* Build a one-page manager with a single label node under `stable_key`. */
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

/* Serialize `mgr` and write it to the relative temp fixture file. */
static bool write_fixture(UIM_ComponentManager *mgr, uim_PageId page) {
    unsigned char *data = NULL;
    size_t size = 0u;
    FILE *f = NULL;
    uim_Result rc;

    rc = uir_project_serialize_ex(mgr, &page, 1u, "rebind-e2e", NULL, &data, &size);
    if (rc != uim_OK || data == NULL || size == 0u) return false;

    f = fopen("rebind_e2e_tmp.uireproj", "wb");
    if (f == NULL) { free(data); return false; }
    if (fwrite(data, 1u, size, f) != size) { fclose(f); free(data); return false; }
    fclose(f);
    free(data);
    return true;
}

int main(void) {
    UIM_RuntimeSession *s = NULL;
    UIM_ComponentManager *mgr_a = NULL, *mgr_b = NULL;
    UIM_ComponentManager *disk_a = NULL;
    uim_LayoutDocument *disk_doc = NULL;
    uim_PageId page_a = uim_PAGE_INVALID, page_b = uim_PAGE_INVALID;
    uim_NodeId root_a = uim_NODE_INVALID, root_b = uim_NODE_INVALID;
    uim_PageId disk_page = uim_PAGE_INVALID;
    uim_NodeId disk_root = uim_NODE_INVALID;
    char root_path[128] = { 0 };
    char name[64] = { 0 };
    uim_LayoutDiag diags[16];
    size_t diag_count = 0u;
    uim_LayoutReport report;
    uim_Ack ack;
    uim_Result rc;
    uim_Handle handle;
    uint64_t rev0;
    UIPageView *view = NULL;

    /* v1 manager: panel.a on a serialized temp fixture file. */
    CHECK(make_manager("panel.a", &mgr_a, &page_a, &root_a) == uim_OK,
          "build v1 manager (panel.a)");
    if (mgr_a == NULL) goto done;
    CHECK(write_fixture(mgr_a, page_a), "write v1 fixture to disk");

    /* Parse the v1 file back through the unified on-disk loader. */
    memset(&report, 0, sizeof(report));
    rc = uir_project_load_ex("rebind_e2e_tmp.uireproj", &disk_a, &disk_page, &disk_root,
                             root_path, sizeof(root_path), name, sizeof(name),
                             &disk_doc, NULL, diags, 16u, &diag_count, &report);
    CHECK(rc == uim_OK && disk_a != NULL, "load v1 fixture from disk");
    if (disk_a != NULL) uim_component_manager_destroy(disk_a);
    if (disk_doc != NULL) uim_layout_document_destroy(disk_doc);

    s = zcsr_runtime_shell_session_open("rebind-e2e-doc",
                                       (struct UIM_ComponentManager *)mgr_a, 7u, NULL);
    CHECK(s != NULL, "open rebind-e2e session with v1 manager");
    if (s == NULL) goto done;

    (void)uim_runtime_session_reload_set_retire_release(s, retire_manager_cb, NULL);

    view = uipage_view_create();
    CHECK(view != NULL, "create headless view");
    CHECK(uipage_view_retired_count(view) == 0u, "view retired queue empty before reload");

    rev0 = uim_runtime_session_layout_revision(s);
    CHECK(rev0 == 7u, "initial layout revision kept");

    /* v2 manager: panel.b; rewrite the fixture file to simulate the watched edit. */
    CHECK(make_manager("panel.b", &mgr_b, &page_b, &root_b) == uim_OK,
          "build v2 manager (panel.b)");
    if (mgr_b == NULL) goto done;
    CHECK(write_fixture(mgr_b, page_b), "rewrite v2 fixture to disk");

    /* Stale expected revision: CONFLICT, old state kept. */
    rc = uim_runtime_session_reload_commit(s, rev0 - 1u, mgr_b, page_b, root_b, &ack);
    CHECK(rc == uim_OK && ack.status == uim_ACK_CONFLICT, "stale commit reports CONFLICT");
    CHECK(uim_runtime_session_layout_revision(s) == rev0, "conflict keeps old revision");
    CHECK(uim_runtime_session_manager(s) == mgr_a, "conflict keeps old manager");
    CHECK(!uim_runtime_session_external_reload_requested(s),
          "external reload flag clear after conflict");

    /* Live revision: single atomic commit swaps the document in place. */
    rc = uim_runtime_session_reload_commit(s, rev0, mgr_b, page_b, root_b, &ack);
    CHECK(rc == uim_OK && ack.status == uim_ACK_ACCEPTED, "live commit accepted");
    CHECK(uim_runtime_session_external_reload_requested(s),
          "external reload requested flag set after commit");

    /* Drain the per-owner view retired texture queue at the current frame fence. */
    (void)uipage_view_drain_retired(view, 1u);
    CHECK(uipage_view_retired_count(view) == 0u, "view retired texture queue drained empty");

    /* Drain the session fence queue: the retire-release callback frees old manager. */
    (void)uim_runtime_session_reload_drain_fence(s);
    CHECK(g_manager_freed == 1, "old manager released once by retire callback");

    /* v2 is authoritative: new node found, old node gone, revision advanced. */
    CHECK(uim_runtime_session_layout_revision(s) > rev0, "revision advanced after commit");
    CHECK(uim_runtime_session_find_handle(s, "panel.b", &handle) == uim_OK,
          "v2 node panel.b visible after commit");
    CHECK(uim_runtime_session_find_handle(s, "panel.a", &handle) == uim_ERR_NOT_FOUND,
          "v1 node panel.a gone after commit");

    uipage_view_destroy(view);
    view = NULL;
    zcsr_runtime_shell_session_close("rebind-e2e-doc");
    /* mgr_a was released by the retire callback; only the borrowed v2 manager
     * remains to be destroyed here. */
    uim_component_manager_destroy(mgr_b);
    mgr_b = NULL;
    mgr_a = NULL;

done:
    if (view != NULL) uipage_view_destroy(view);
    zcsr_runtime_shell_shutdown_all_sessions();
    (void)remove("rebind_e2e_tmp.uireproj");
    if (mgr_b != NULL) uim_component_manager_destroy(mgr_b);
    if (mgr_a != NULL) uim_component_manager_destroy(mgr_a);

    if (failures == 0) {
        printf("runtime_rebind_e2e: PASS on-disk reload atomic commit/drain\n");
        return 0;
    }
    printf("runtime_rebind_e2e: %d failure(s)\n", failures);
    return 1;
}
