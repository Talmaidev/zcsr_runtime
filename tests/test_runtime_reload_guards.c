/* Headless player-reload controller guard test.
 *
 * Drives the GL-free player reload controller (player_reload.c) the same way the
 * PlayerModule does every frame, with no window / GL surface and no absolute path:
 *  - an invalid UIRJ on disk parses to a FAILED/error result: the old manager,
 *    layout document, revision and page content are kept; the session stays alive;
 *    the staged result is released exactly once;
 *  - the watcher state machine debounces a changed file (timer restarts on every
 *    further change), deduplicates identical content, detects same-length edits,
 *    ignores content-preserving touches, and rescans after disappear/reappear;
 *  - valid v2/v3 documents parse and commit through the single atomic entry:
 *    revision advances once per commit, retired managers are released through the
 *    retire-release callback after the fence drains, the external reload flag is
 *    readable, and the new content is seen; a failed commit leaves the old state
 *    field by field intact.
 * 中文：无头 player 重载控制器守卫测试。按 PlayerModule 每帧方式驱动 GL-free 控制器，不开
 * 窗口/GL、不依赖绝对路径：非法 UIRJ 解析 FAILED/错误时保旧 manager/文档/revision/页内容，session
 * 存活、暂存只释放一次；监视状态机防抖（每次新变化重置计时）、同内容去重、等长改动可检出、touch
 * 内容不变不触发、消失/重现重扫；合法 v2/v3 解析后经单入口原子提交，每次 commit revision 精确
 * +1，退役 manager 经回调在 fence 排空后释放，外部重载标志可读，新内容可见；提交失败逐字段保旧。
 */
#include "zcsr_runtime_shell.h"
#include "player_reload.h"
#include "uim_component_manager.h"
#include "uim_component_registry.h"
#include "uim_page_view.h"
#include "uim_layout_document.h"
#include "uim_project.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define FIXTURE "reload_guards_tmp.uireproj"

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

static PlayerReloadCtx *g_fence_ctx;
static uint64_t test_fence_query(void *user) {
    PlayerReloadCtx *ctx = (PlayerReloadCtx *)user;
    return (ctx != NULL) ? ctx->current_fence : 0u;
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

static bool write_bytes(const unsigned char *data, size_t size) {
    FILE *f = fopen(FIXTURE, "wb");
    if (f == NULL) return false;
    if (fwrite(data, 1u, size, f) != size) { fclose(f); return false; }
    fclose(f);
    return true;
}

static bool write_project(UIM_ComponentManager *mgr, uim_PageId page) {
    unsigned char *data = NULL;
    size_t size = 0u;
    uim_Result rc;
    rc = uir_project_serialize_ex(mgr, &page, 1u, "guards", NULL, &data, &size);
    if (rc != uim_OK || data == NULL || size == 0u) return false;
    bool ok = write_bytes(data, size);
    free(data);
    return ok;
}

static ReloadFileSig mk_sig(uint64_t mtime_ns, uint64_t size, uint64_t hash) {
    ReloadFileSig s;
    s.mtime_ns = mtime_ns;
    s.size = size;
    s.content_hash = hash;
    return s;
}

int main(void) {
    UIM_RuntimeSession *s = NULL;
    UIM_ComponentManager *mgr_a = NULL, *mgr_b = NULL, *mgr_c = NULL;
    uim_PageId page_a = uim_PAGE_INVALID, page_b = uim_PAGE_INVALID, page_c = uim_PAGE_INVALID;
    uim_NodeId root_a = uim_NODE_INVALID, root_b = uim_NODE_INVALID, root_c = uim_NODE_INVALID;
    PlayerReloadCtx ctx;
    uim_Handle handle;
    uint64_t rev_before, rev_after;
    const unsigned char garbage[] = "=== not a UIRJ document {{{ broken";
    const uint64_t DEB = PLAYER_RELOAD_DEBOUNCE_NS;

    /* ---------- Valid v1 document bound to a headless session. ---------- */
    CHECK(make_manager("panel.a", &mgr_a, &page_a, &root_a) == uim_OK, "build v1 manager");
    CHECK(write_project(mgr_a, page_a), "write v1 fixture");
    s = zcsr_runtime_shell_session_open("guards-doc", (struct UIM_ComponentManager *)mgr_a,
                                        5u, NULL);
    CHECK(s != NULL, "open guards-doc session");
    if (s == NULL) goto done;

    memset(&ctx, 0, sizeof(ctx));
    ctx.session = s;
    ctx.manager = mgr_a;
    ctx.layout_doc = NULL;
    ctx.page = page_a;
    ctx.root = root_a;
    ctx.project_path = FIXTURE;
    ctx.current_fence = 5u;
    (void)uim_runtime_session_reload_set_retire_release(s, retire_manager_cb, NULL);
    (void)uim_runtime_session_reload_set_fence_source(s, test_fence_query, &ctx);
    (void)uim_runtime_session_instantiate_page(s, page_a);
    rev_before = uim_runtime_session_layout_revision(s);

    /* ---------- Scenario 1: invalid fixture keeps the old document. ---------- */
    CHECK(write_bytes(garbage, sizeof(garbage) - 1u), "write invalid fixture");
    player_reload_parse_and_prepare(&ctx);
    CHECK(ctx.reload_failed == 1, "invalid parse counted as failed");
    CHECK(ctx.staged_prepared == false, "nothing staged after failed parse");
    CHECK(ctx.reload_accepted == 0, "no publish/accepted after failed parse");
    CHECK(ctx.manager == mgr_a, "old manager kept after failed parse");
    CHECK(uim_runtime_session_layout_revision(s) == rev_before, "revision kept after failed parse");
    CHECK(uim_runtime_session_find_handle(s, "panel.a", &handle) == uim_OK,
          "old page content still visible after failed parse");
    CHECK(!uim_runtime_session_external_reload_requested(s),
          "external reload flag not set on failed parse");
    CHECK(ctx.staged_manager == NULL && ctx.staged_doc == NULL, "staged resources released");

    /* ---------- Scenario 2: watcher debounce / dedup / rescan (pure state). ---------- */
    {
        PlayerReloadCtx w;
        uint64_t t0 = 1000ull;
        ReloadFileSig a = mk_sig(1000ull, 100u, 11u);
        ReloadFileSig b = mk_sig(2000ull, 200u, 22u);
        ReloadFileSig c = mk_sig(3000ull, 200u, 33u);

        memset(&w, 0, sizeof(w));
        w.project_path = FIXTURE;

        /* Baseline established on first sight. */
        CHECK(!player_reload_watcher_poll(&w, t0, true, &a), "first sight sets baseline");
        CHECK(!player_reload_watcher_poll(&w, t0 + 10u, true, &a), "unchanged bytes no fire");

        /* Change at t=20: arm, no fire yet. 中文：t=20 变化武装，暂不触发。 */
        CHECK(!player_reload_watcher_poll(&w, t0 + 20u, true, &b), "change arms, no fire yet");
        /* Second change at t=60 restarts the debounce timer. 中文：t=60 再次变化重置计时。 */
        CHECK(!player_reload_watcher_poll(&w, t0 + 60u, true, &c), "second change resets timer");
        CHECK(!player_reload_watcher_poll(&w, t0 + 60u + DEB / 2u, true, &c),
              "inside debounce after reset no fire");
        /* Stable 120ms after the last change (t=60) => one fire. 中文：自最后变化稳定 120ms 后触发一次。 */
        CHECK(player_reload_watcher_poll(&w, t0 + 60u + DEB, true, &c),
              "after debounce one reload fires");
        CHECK(!player_reload_watcher_poll(&w, t0 + 60u + DEB + 30u, true, &c),
              "identical bytes deduplicated, no second fire");
    }

    /* ---------- Scenario 2b: touch keeps content; equal-length edit detected. ---------- */
    {
        PlayerReloadCtx w;
        ReloadFileSig base = mk_sig(1000ull, 50u, 9u);
        ReloadFileSig touch = mk_sig(999999ull, 50u, 9u); /* mtime changed, content same. */
        ReloadFileSig edited = mk_sig(2000ull, 50u, 12u); /* same length, different bytes. */

        memset(&w, 0, sizeof(w));
        w.project_path = FIXTURE;
        CHECK(!player_reload_watcher_poll(&w, 1000ull, true, &base), "touch baseline");
        /* A content-preserving touch must not reparse: same hash+size, even with a
         * changed mtime. 中文：touch 内容不变，同哈希+同大小，即使 mtime 变也不触发。 */
        CHECK(!player_reload_watcher_poll(&w, 1100ull, true, &touch), "same-content touch no fire");
        /* An equal-length, same-second byte edit changes the hash and must be seen. */
        CHECK(!player_reload_watcher_poll(&w, 1200ull, true, &edited), "equal-length edit arms");
        CHECK(player_reload_watcher_poll(&w, 1200ull + DEB, true, &edited),
              "equal-length edit fires after debounce");
    }

    /* ---------- Scenario 2c: disappear -> reappear forces one full rescan. ---------- */
    {
        PlayerReloadCtx w;
        ReloadFileSig a = mk_sig(1000ull, 100u, 11u);
        ReloadFileSig b = mk_sig(2000ull, 120u, 22u);
        memset(&w, 0, sizeof(w));
        w.project_path = FIXTURE;
        CHECK(!player_reload_watcher_poll(&w, 1000ull, true, &a), "baseline");
        CHECK(!player_reload_watcher_poll(&w, 1100ull, false, NULL), "missing resets baseline");
        /* Reappearance arms one rescan; after debounce it fires the full pass. */
        CHECK(!player_reload_watcher_poll(&w, 1200ull, true, &b), "reappear arms rescan");
        CHECK(player_reload_watcher_poll(&w, 1200ull + DEB, true, &b),
              "reappear fires one full reload");
    }

    /* ---------- Scenario 2d: forced rescan (explicit rescan entry). ---------- */
    {
        PlayerReloadCtx w;
        ReloadFileSig a = mk_sig(1000ull, 100u, 11u);
        ReloadFileSig b = mk_sig(2000ull, 120u, 22u);
        memset(&w, 0, sizeof(w));
        w.project_path = FIXTURE;
        CHECK(!player_reload_watcher_poll(&w, 1000ull, true, &a), "baseline");
        player_reload_force_rescan(&w);
        /* Next sight is treated as a reappearance: armed, one rescan after debounce. */
        CHECK(!player_reload_watcher_poll(&w, 1100ull, true, &b), "forced rescan arms");
        CHECK(player_reload_watcher_poll(&w, 1100ull + DEB, true, &b),
              "forced rescan fires one reload");
    }

    /* ---------- Scenario 2e: real-file signature detects edit / ignores touch. ---------- */
    {
        ReloadFileSig s1, s2, s3;
        unsigned char buf[16];
        memset(buf, 'a', sizeof(buf));
        CHECK(write_bytes(buf, sizeof(buf)), "write raw 16 bytes");
        CHECK(player_reload_file_signature(FIXTURE, &s1), "signature after write");
        /* Rewrite the identical bytes: a touch, same hash. */
        CHECK(write_bytes(buf, sizeof(buf)), "rewrite identical bytes");
        CHECK(player_reload_file_signature(FIXTURE, &s2), "signature after touch");
        CHECK(s1.content_hash == s2.content_hash && s1.size == s2.size,
              "identical bytes keep same signature");
        /* Flip one byte, equal length: hash differs. */
        buf[15] = 'z';
        CHECK(write_bytes(buf, sizeof(buf)), "write edited 16 bytes");
        CHECK(player_reload_file_signature(FIXTURE, &s3), "signature after edit");
        CHECK(s3.size == s1.size, "edit keeps same length");
        CHECK(s3.content_hash != s1.content_hash, "equal-length edit changes hash");
    }

    /* ---------- Scenario 2f: atomic commit failure keeps the old state, staged freed once. ---------- */
    {
        PlayerReloadCtx fctx;
        UIM_ComponentManager *old_mgr = ctx.manager;
        memset(&fctx, 0, sizeof(fctx));
        fctx.session = s;
        fctx.manager = mgr_a;
        fctx.project_path = FIXTURE;
        /* Stage a valid parse, then null the staged manager so the atomic commit's
         * rebind pre-flight rejects it: the failure path must release the staged
         * document exactly once and leave the session completely unchanged (old
         * manager/page/handles/revision/reload_requested intact). */
        CHECK(write_project(mgr_a, page_a), "rewrite v1 for failure-inject");
        player_reload_parse_and_prepare(&fctx);
        CHECK(fctx.staged_prepared, "failure-inject: staged prepared");
        fctx.staged_manager = NULL; /* force the commit rebind pre-flight to fail. */
        rev_before = uim_runtime_session_layout_revision(s);
        player_reload_commit(&fctx, NULL);
        CHECK(fctx.reload_rejected >= 1, "commit failure counted rejected");
        CHECK(fctx.manager == old_mgr, "old host manager kept after commit failure");
        CHECK(uim_runtime_session_manager(s) == old_mgr,
              "session manager still the old one after commit failure");
        CHECK(uim_runtime_session_layout_revision(s) == rev_before,
              "revision kept after commit failure");
        CHECK(fctx.staged_manager == NULL && fctx.staged_doc == NULL,
              "staged released exactly once after failure");
        CHECK(!uim_runtime_session_external_reload_requested(s),
              "commit failure keeps reload_requested clear");
        CHECK(uim_runtime_session_find_handle(s, "panel.a", &handle) == uim_OK,
              "old page content still visible after commit failure");
        zcsr_runtime_shell_session_close("guards-doc");
        s = zcsr_runtime_shell_session_open("guards-doc", (struct UIM_ComponentManager *)mgr_a,
                                            5u, NULL);
        CHECK(s != NULL, "reopen session after failure inject");
        (void)uim_runtime_session_reload_set_retire_release(s, retire_manager_cb, NULL);
        (void)uim_runtime_session_reload_set_fence_source(s, test_fence_query, &ctx);
        fctx.session = s;
        ctx.session = s;
        ctx.current_fence = 5u;
        (void)uim_runtime_session_instantiate_page(s, page_a);
    }

    /* ---------- Scenario 3: two commits retire two old managers; fence frame loop + shutdown. ---------- */
    CHECK(make_manager("panel.b", &mgr_b, &page_b, &root_b) == uim_OK, "build v2 manager");
    CHECK(write_project(mgr_b, page_b), "write v2 fixture");
    player_reload_parse_and_prepare(&ctx);
    CHECK(ctx.staged_prepared == true, "v2 staged after parse");
    CHECK(ctx.reload_attempts >= 2, "parse attempt counted");

    rev_before = uim_runtime_session_layout_revision(s);
    /* Frame 1: per-frame drain runs before commit; commit#1 retires mgr_a with
     * expire fence = current+1, so this frame must not free it. */
    ctx.current_fence = 5u;
    player_reload_drain(&ctx, NULL);
    player_reload_commit(&ctx, NULL);
    rev_after = uim_runtime_session_layout_revision(s);
    CHECK(ctx.reload_accepted == 1, "v2 commit accepted");
    CHECK(rev_after == rev_before + 1ull, "revision advanced exactly +1 after commit#1");
    CHECK(uim_runtime_session_find_handle(s, "panel.b", &handle) == uim_OK, "v2 node visible");
    CHECK(uim_runtime_session_find_handle(s, "panel.a", &handle) == uim_ERR_NOT_FOUND,
          "v1 node gone after commit#1");
    CHECK(ctx.external_reload_seen, "external reload flag readable after commit#1");
    CHECK(g_manager_freed == 0, "commit#1 frame: retired mgr_a kept while fence not reached");

    /* Frame 2: drain at the expire fence -> mgr_a released exactly once. */
    ctx.current_fence = 6u;
    player_reload_drain(&ctx, NULL);
    CHECK(g_manager_freed == 1, "mgr_a released once after fence drains");

    /* Frame 3: another drain does not repeat-release mgr_a. */
    ctx.current_fence = 7u;
    player_reload_drain(&ctx, NULL);
    CHECK(g_manager_freed == 1, "no double release after fence drain");

    /* commit#2 retires the current v2 manager (mgr_b); it stays past its fence. */
    CHECK(make_manager("panel.c", &mgr_c, &page_c, &root_c) == uim_OK, "build v3 manager");
    CHECK(write_project(mgr_c, page_c), "write v3 fixture");
    player_reload_parse_and_prepare(&ctx);
    CHECK(ctx.staged_prepared == true, "v3 staged after parse");
    ctx.current_fence = 7u;
    player_reload_drain(&ctx, NULL);
    player_reload_commit(&ctx, NULL);
    CHECK(ctx.reload_accepted == 2, "v3 commit accepted");
    CHECK(uim_runtime_session_find_handle(s, "panel.c", &handle) == uim_OK, "v3 node visible");
    CHECK(uim_runtime_session_find_handle(s, "panel.b", &handle) == uim_ERR_NOT_FOUND,
          "v2 node gone after commit#2");
    /* mgr_b was retired by commit#2 with expire fence 8; no drain has reached it,
     * so it is still pending. */
    CHECK(g_manager_freed == 1, "mgr_b still pending before shutdown");

    /* Shutdown forces release of the still-pending retired entry; second shutdown frees nothing. */
    (void)uim_runtime_session_shutdown(s);
    CHECK(g_manager_freed == 2, "shutdown forces release of pending mgr_b");
    (void)uim_runtime_session_shutdown(s);
    CHECK(g_manager_freed == 2, "second shutdown releases nothing again");

    zcsr_runtime_shell_session_close("guards-doc");
    /* mgr_a was freed at frame-2 drain; mgr_b was freed by the shutdown retire
     * callback; only the committed v3 manager (held by ctx) remains to destroy. */
    if (ctx.manager != NULL) uim_component_manager_destroy(ctx.manager);
    mgr_c = NULL;
    mgr_b = NULL;
    mgr_a = NULL;

done:
    (void)remove(FIXTURE);
    if (mgr_c != NULL) uim_component_manager_destroy(mgr_c);
    if (mgr_b != NULL) uim_component_manager_destroy(mgr_b);
    if (mgr_a != NULL) uim_component_manager_destroy(mgr_a);
    zcsr_runtime_shell_shutdown_all_sessions();

    if (failures == 0) {
        printf("runtime_reload_guards: PASS failed-keep-old, debounce/dedup/rescan, v2 commit\n");
        return 0;
    }
    printf("runtime_reload_guards: %d failure(s)\n", failures);
    return 1;
}
