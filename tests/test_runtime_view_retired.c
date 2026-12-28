/* Headless view retired-texture fence seam test.
 *
 * Drives uipage_view_submit_retired / uipage_view_drain_retired /
 * uipage_view_retired_count directly, with no GL surface: multiple retired handles
 * are submitted at different fences; each drain releases only the entries whose
 * fence has been reached, each exactly once, a repeated drain does not repeat a
 * release, and the pending count is monotonic.
 * 中文：无头视图退役纹理 fence seam 单测。直接驱动 submit/drain/count，无 GL 表面：多个不同 fence
 * 的退役句柄入队，每次 drain 只释放到期项、各恰好一次、重复 drain 不重复释放、计数单调递减。
 */
#include "uim_page_view.h"
#include "uim_runtime_session.h"
#include "zcsr/ui_paint.h"

#include <stdio.h>

#define CHECK(cond, msg)                                                     \
    do {                                                                     \
        if (!(cond)) {                                                       \
            printf("FAIL: %s\n", (msg));                                     \
            ++failures;                                                      \
        }                                                                    \
    } while (0)

static int failures = 0;

static zcsr_paint_texture_handle mk_handle(uint32_t index) {
    zcsr_paint_texture_handle h;
    h.index = index;
    h.generation = 1u;
    return h;
}

int main(void) {
    UIPageView *view = uipage_view_create();
    zcsr_paint_texture_handle h1, h2, h3;
    CHECK(view != NULL, "create headless view");
    if (view == NULL) goto done;

    CHECK(uipage_view_retired_count(view) == 0u, "retired queue empty initially");

    h1 = mk_handle(1u); /* fence 2 */
    h2 = mk_handle(2u); /* fence 5 */
    h3 = mk_handle(3u); /* fence 8 */
    CHECK(uipage_view_submit_retired(view, h1, 2u) == uim_OK, "submit h1 fence 2");
    CHECK(uipage_view_submit_retired(view, h2, 5u) == uim_OK, "submit h2 fence 5");
    CHECK(uipage_view_submit_retired(view, h3, 8u) == uim_OK, "submit h3 fence 8");
    CHECK(uipage_view_retired_count(view) == 3u, "three retired entries pending");

    /* Pre-expiry frame: fence 1 has not reached any retired entry; nothing released. */
    (void)uipage_view_drain_retired(view, 1u);
    CHECK(uipage_view_retired_count(view) == 3u, "fence 1 drains nothing, all pending");
    (void)uipage_view_drain_retired(view, 1u);
    CHECK(uipage_view_retired_count(view) == 3u, "repeat drain fence 1 releases nothing");

    /* Drain fence 2: only h1 expires; h2/h3 stay queued. */
    (void)uipage_view_drain_retired(view, 2u);
    CHECK(uipage_view_retired_count(view) == 2u, "fence 2 drains h1 only");
    (void)uipage_view_drain_retired(view, 2u);
    CHECK(uipage_view_retired_count(view) == 2u, "repeat drain fence 2 releases nothing");

    /* Drain fence 5: h2 expires, h3 still pending. */
    (void)uipage_view_drain_retired(view, 5u);
    CHECK(uipage_view_retired_count(view) == 1u, "fence 5 drains h2 only");
    (void)uipage_view_drain_retired(view, 5u);
    CHECK(uipage_view_retired_count(view) == 1u, "repeat drain fence 5 releases nothing");

    /* Drain fence 8: h3 expires; queue empty. */
    (void)uipage_view_drain_retired(view, 8u);
    CHECK(uipage_view_retired_count(view) == 0u, "fence 8 drains h3, queue empty");
    (void)uipage_view_drain_retired(view, 8u);
    CHECK(uipage_view_retired_count(view) == 0u, "repeat drain fence 8 releases nothing");

    uipage_view_destroy(view);
    view = NULL;

done:
    if (view != NULL) uipage_view_destroy(view);
    if (failures == 0) {
        printf("runtime_view_retired: PASS fence-ordered one-shot retired queue\n");
        return 0;
    }
    printf("runtime_view_retired: %d failure(s)\n", failures);
    return 1;
}
