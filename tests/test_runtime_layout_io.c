/* Headless runtime-side layout I/O and DPI supply test.
 *
 * Verifies, without a window / GL surface / engine scene or any absolute path:
 *  - the unified in-memory project round-trip keeps the persisted layout revision
 *    and document id (body + layout section);
 *  - a UIPageView accepts a runtime-supplied DPI scale (125% / 150%) and reports
 *    it back instead of a hard-coded 1.0;
 *  - the input scale converts an absolute point once (point = raw / dpi) and a
 *    relative delta with sensitivity only.
 * 中文：无头 runtime 侧布局 I/O 与 DPI 供给测试。不开窗口/GL 表面/引擎场景，也不依赖绝对路径：
 * 统一内存往返保留持久化布局修订值与文档 ID；UIPageView 接受运行时供给的 125%/150% DPI
 * 并回读；输入缩放绝对点位只除一次 dpi，相对位移才施加 sensitivity。
 */
#include "uim_project.h"
#include "uim_layout_document.h"
#include "uim_component_manager.h"
#include "uim_component_registry.h"
#include "uim_page_view.h"
#include "uim_input_scale.h"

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

static void test_revision_roundtrip(void) {
    UIM_ComponentManager *mgr = NULL;
    UIM_ComponentManager *mgr2 = NULL;
    uim_PageId page = uim_PAGE_INVALID;
    uim_LayoutDocument *doc = NULL;
    uim_LayoutDocument *doc2 = NULL;
    unsigned char *data = NULL;
    size_t size = 0u;
    uim_PageId out_page = uim_PAGE_INVALID;
    uim_NodeId out_root = uim_NODE_INVALID;
    char out_name[64] = { 0 };
    UIM_ComponentManagerConfig config;
    uim_Result rc;

    memset(&config, 0, sizeof(config));
    rc = uim_component_manager_create(&config, &mgr);
    CHECK(rc == uim_OK, "manager create");
    CHECK(mgr != NULL, "manager non-null");
    rc = uim_page_create(mgr, "settings", &page);
    CHECK(rc == uim_OK, "page create");
    {
        uim_NodeDesc desc;
        uim_NodeId node = uim_NODE_INVALID;
        memset(&desc, 0, sizeof(desc));
        desc.stable_key = "panel.a";
        desc.page_id = page;
        desc.component_id = uim_COMPONENT_LABEL;
        desc.local_rect = (uim_Rect){ 0.0f, 0.0f, 200.0f, 40.0f };
        desc.visible = true;
        desc.enabled = true;
        rc = uim_node_create(mgr, &desc, &node);
        CHECK(rc == uim_OK, "node create");
    }

    doc = uim_layout_document_create();
    CHECK(doc != NULL, "layout doc create");
    (void)uim_layout_document_set_layout_revision(doc, 42u);
    (void)uim_layout_document_set_document_id(doc, "roundtrip-doc");
    (void)uim_layout_document_add_page(doc, "settings");

    rc = uir_project_serialize_ex(mgr, &page, 1u, "roundtrip", doc, &data, &size);
    CHECK(rc == uim_OK && data != NULL && size > 0u, "serialize_ex");

    rc = uir_project_deserialize_ex(data, size, &mgr2, &out_page, &out_root,
                                    out_name, sizeof(out_name), &doc2,
                                    NULL, NULL, 0u, NULL, NULL);
    CHECK(rc == uim_OK, "deserialize_ex");
    CHECK(doc2 != NULL, "layout document restored");
    CHECK(uim_layout_document_layout_revision(doc2) == 42u,
          "layout revision round-trips");
    CHECK(strcmp(uim_layout_document_document_id(doc2), "roundtrip-doc") == 0,
          "document id round-trips");

    free(data);
    uim_layout_document_destroy(doc2);
    uim_layout_document_destroy(doc);
    uim_component_manager_destroy(mgr2);
    uim_component_manager_destroy(mgr);
}

static void test_dpi_supply(void) {
    UIPageView *view = uipage_view_create();
    CHECK(view != NULL, "view create");

    CHECK(uipage_view_set_dpi_scale(view, 1.25f), "set view dpi 1.25");
    CHECK(uipage_view_dpi_scale(view) > 1.24f && uipage_view_dpi_scale(view) < 1.26f,
          "view reports 125% DPI");
    CHECK(uipage_view_set_dpi_scale(view, 1.50f), "set view dpi 1.50");
    CHECK(uipage_view_dpi_scale(view) > 1.49f && uipage_view_dpi_scale(view) < 1.51f,
          "view reports 150% DPI");
    uipage_view_destroy(view);

    uim_InputScale scale;
    CHECK(uim_input_scale_init(&scale, 1.25f, 1.0f) == uim_OK,
          "input scale init at 125%");
    float px = 0.0f, py = 0.0f;
    CHECK(uim_input_scale_point(&scale, 125.0f, 25.0f, &px, &py) == uim_OK,
          "absolute point converts");
    CHECK(px > 99.0f && px < 101.0f, "point = raw / dpi (one division)");
    float dx = 0.0f, dy = 0.0f;
    CHECK(uim_input_scale_delta(&scale, 25.0f, 0.0f, &dx, &dy) == uim_OK,
          "relative delta converts");
    CHECK(dx > 19.0f && dx < 21.0f, "delta = raw / dpi * sensitivity");
}

int main(void) {
    test_revision_roundtrip();
    test_dpi_supply();

    if (failures == 0) {
        printf("runtime_layout_io: PASS revision round-trip + DPI supply\n");
        return 0;
    }
    printf("runtime_layout_io: %d failure(s)\n", failures);
    return 1;
}
