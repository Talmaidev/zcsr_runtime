#include "player_reload.h"
#include "uim_component_runtime.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#if defined(_WIN32)
#include <windows.h>
#else
#include <sys/stat.h>
#include <unistd.h>
#endif

/* FNV-1a 64 constants. 中文：FNV-1a 64 常量。 */
#define PLAYER_RELOAD_HASH_PRIME 1099511628211ull
#define PLAYER_RELOAD_HASH_SEED 14695981039346656037ull
#define PLAYER_RELOAD_READ_CHUNK (64u * 1024u)

static uint64_t fnv1a64_update(uint64_t hash, const unsigned char *buf, size_t n) {
    size_t i;
    for (i = 0u; i < n; ++i) {
        hash ^= buf[i];
        hash *= PLAYER_RELOAD_HASH_PRIME;
    }
    return hash;
}

/* Retire-release callback: the session fence queue dispatches one release per
 * retired ComponentManager after drain_fence. The rebind primitive retires the
 * previous manager into this queue itself; this callback owns its destruction.
 * 中文：退役释放回调：drain_fence 后 session 队列逐条释放 ComponentManager；rebind 已把旧 manager
 * 排入该队列，销毁由本回调负责。 */
static void player_retire_manager_release(void *resource, void *user) {
    (void)user;
    if (resource != NULL)
        uim_component_manager_destroy((UIM_ComponentManager *)resource);
}

/* Host fence query: the session fence source reads the current frame fence held by
 * the controller. Retired resources expire one fence after submission, so a drain
 * on the submitting frame keeps them queued; a later drain releases them once.
 * 中文：宿主 fence 查询：session 门控源读取控制器当前帧 fence。退役资源在提交后下一 fence 到期，
 * 提交当帧 drain 保留，后续 drain 释放一次。 */
static uint64_t player_reload_fence_query(void *user) {
    PlayerReloadCtx *ctx = (PlayerReloadCtx *)user;
    return (ctx != NULL) ? ctx->current_fence : 0u;
}

void player_reload_init(PlayerReloadCtx *ctx) {
    if (ctx == NULL) return;
    memset(ctx, 0, sizeof(*ctx));
}

void player_reload_release_staged(PlayerReloadCtx *ctx) {
    if (ctx == NULL) return;
    if (ctx->staged_manager != NULL) {
        uim_component_manager_destroy(ctx->staged_manager);
        ctx->staged_manager = NULL;
    }
    if (ctx->staged_doc != NULL) {
        uim_layout_document_destroy(ctx->staged_doc);
        ctx->staged_doc = NULL;
    }
    ctx->staged_page = uim_PAGE_INVALID;
    ctx->staged_root = uim_NODE_INVALID;
    ctx->staged_root_path[0] = '\0';
    ctx->staged_name[0] = '\0';
    ctx->staged_prepared = false;
    ctx->staged_expected_rev = 0u;
}

void player_reload_bind_session(PlayerReloadCtx *ctx) {
    if (ctx == NULL || ctx->session == NULL) return;
    (void)uim_runtime_session_reload_set_retire_release(ctx->session,
                                                        player_retire_manager_release, NULL);
    (void)uim_runtime_session_reload_set_fence_source(ctx->session,
                                                       player_reload_fence_query, ctx);
}

bool player_reload_file_signature(const char *path, ReloadFileSig *out_sig) {
    FILE *f;
    unsigned char chunk[PLAYER_RELOAD_READ_CHUNK];
    uint64_t hash = PLAYER_RELOAD_HASH_SEED;
    size_t n;

    if (path == NULL || out_sig == NULL) return false;
    memset(out_sig, 0, sizeof(*out_sig));

#if defined(_WIN32)
    {
        WIN32_FILE_ATTRIBUTE_DATA attr;
        ULARGE_INTEGER ft;
        if (!GetFileAttributesExA(path, GetFileExInfoStandard, &attr)) return false;
        ft.LowPart = attr.ftLastWriteTime.dwLowDateTime;
        ft.HighPart = attr.ftLastWriteTime.dwHighDateTime;
        /* FILETIME is 100ns ticks; convert to nanoseconds. */
        out_sig->mtime_ns = ft.QuadPart * 100ull;
        out_sig->size = ((uint64_t)attr.nFileSizeHigh << 32) | attr.nFileSizeLow;
    }
#else
    {
        struct stat st;
        if (stat(path, &st) != 0) return false;
        out_sig->mtime_ns = (uint64_t)st.st_mtim.tv_sec * 1000000000ull +
                             (uint64_t)st.st_mtim.tv_nsec;
        out_sig->size = (uint64_t)st.st_size;
    }
#endif

    /* Stream the bytes through FNV-1a 64 so same-length, same-second edits still
     * change the hash, while an unchanged file (touch) keeps the same hash. */
    f = fopen(path, "rb");
    if (f == NULL) return false;
    while ((n = fread(chunk, 1u, sizeof(chunk), f)) > 0u)
        hash = fnv1a64_update(hash, chunk, n);
    fclose(f);
    out_sig->content_hash = hash;
    return true;
}

void player_reload_force_rescan(PlayerReloadCtx *ctx) {
    if (ctx == NULL) return;
    ctx->watch_have_baseline = false;
    ctx->watch_armed = false;
    ctx->watch_was_missing = true;
}

bool player_reload_watcher_poll(PlayerReloadCtx *ctx, uint64_t now_ns,
                                bool exists, const ReloadFileSig *sig) {
    if (ctx == NULL || ctx->project_path == NULL) return false;

    if (!exists) {
        /* Missing file: drop the baseline; mark the gap so a later reappearance
         * forces one complete parse/validate/prepare instead of a benign reset. */
        ctx->watch_have_baseline = false;
        ctx->watch_armed = false;
        ctx->watch_was_missing = true;
        return false;
    }
    if (sig == NULL) return false;

    if (!ctx->watch_have_baseline) {
        ctx->watch_sig = *sig;
        ctx->watch_have_baseline = true;
        if (ctx->watch_was_missing) {
            /* Reappeared after a gap: arm one rescan after the debounce window. */
            ctx->watch_armed = true;
            ctx->watch_arm_ns = now_ns;
            ctx->watch_pending = *sig;
        } else {
            ctx->watch_armed = false;
        }
        ctx->watch_was_missing = false;
        return false;
    }

    if (!ctx->watch_armed) {
        /* Deduplicate unchanged content: same hash + size means no reparse even if
         * the mtime changed (a plain touch). */
        if (sig->content_hash == ctx->watch_sig.content_hash &&
            sig->size == ctx->watch_sig.size)
            return false;
        ctx->watch_armed = true;
        ctx->watch_arm_ns = now_ns;
        ctx->watch_pending = *sig;
        return false;
    }

    /* Armed: only a further, *different* content change restarts the debounce
     * timer; the pending signature itself does not re-trigger a reset each poll. */
    if (!(sig->content_hash == ctx->watch_pending.content_hash &&
          sig->size == ctx->watch_pending.size)) {
        ctx->watch_arm_ns = now_ns;
        ctx->watch_pending = *sig;
    }

    if (now_ns - ctx->watch_arm_ns < PLAYER_RELOAD_DEBOUNCE_NS) return false;

    /* Debounced change: fire one parse/prepare pass, then re-arm the baseline. */
    player_reload_parse_and_prepare(ctx);
    ctx->watch_sig = *sig;
    ctx->watch_armed = false;
    return true;
}

void player_reload_parse_and_prepare(PlayerReloadCtx *ctx) {
    uim_LayoutDiag diags[16];
    size_t diag_count = 0u;
    uim_LayoutReport report;
    UIM_ComponentManager *t_mgr = NULL;
    uim_LayoutDocument *t_doc = NULL;
    uim_PageId t_page = uim_PAGE_INVALID;
    uim_NodeId t_root = uim_NODE_INVALID;
    char t_root_path[UIR_PROJECT_PATH_CAP];
    char t_name[UIR_PROJECT_NAME_CAP];
    uim_Result rc;

    if (ctx == NULL || ctx->session == NULL || ctx->project_path == NULL) return;

    ctx->reload_attempts++;
    memset(&report, 0, sizeof(report));
    rc = uir_project_load_ex(ctx->project_path, &t_mgr, &t_page, &t_root,
                             t_root_path, sizeof(t_root_path), t_name, sizeof(t_name),
                             &t_doc, NULL, diags, 16u, &diag_count, &report);
    if (rc != uim_OK || t_mgr == NULL || report.status == UIM_LAYOUT_FAILED) {
        ctx->reload_failed++;
        fprintf(stderr, "player: reload FAILED (rc=%d status=%d), keeping old document\n",
                (int)rc, (int)report.status);
        if (t_mgr != NULL) uim_component_manager_destroy(t_mgr);
        if (t_doc != NULL) uim_layout_document_destroy(t_doc);
        return;
    }

    /* Capture the current revision for the atomic commit; a stale reload is
     * reported CONFLICT by the session at commit time. */
    ctx->staged_expected_rev = uim_runtime_session_layout_revision(ctx->session);

    /* Hold the staged resource until the frame-boundary commit. The controller owns
     * the staged manager/document until commit; on any failure release_staged frees
     * them exactly once (single ownership, no double destroy). */
    ctx->staged_manager = t_mgr;
    ctx->staged_doc = t_doc;
    ctx->staged_page = t_page;
    ctx->staged_root = t_root;
    snprintf(ctx->staged_root_path, sizeof(ctx->staged_root_path), "%s", t_root_path);
    snprintf(ctx->staged_name, sizeof(ctx->staged_name), "%s", t_name);
    ctx->staged_prepared = true;
}

void player_reload_drain(PlayerReloadCtx *ctx, UIPageView *view) {
    if (ctx == NULL || ctx->session == NULL) return;
    /* Per-frame: release retired textures/resources whose fence has reached the
     * current frame; still-pending entries stay queued. 中文：每帧排空：释放 fence 已到期的退役
     * 纹理/资源，未到期项保留。 */
    if (view != NULL)
        (void)uipage_view_drain_retired(view, ctx->current_fence);
    (void)uim_runtime_session_reload_drain_fence(ctx->session);
}

void player_reload_commit(PlayerReloadCtx *ctx, UIPageView *view) {
    uim_Ack ack;
    uim_Result rc;

    if (ctx == NULL || ctx->session == NULL || !ctx->staged_prepared) return;
    (void)view; /* fence draining is the per-frame player_reload_drain's job. */

    {
        uim_LayoutDocument *old_doc = ctx->layout_doc;
        UIM_ComponentManager *new_mgr = ctx->staged_manager;
        uim_LayoutDocument *new_doc = ctx->staged_doc;
        uim_PageId new_page = ctx->staged_page;
        uim_NodeId new_root = ctx->staged_root;

        /* Single-entry atomic commit: revision gating, transactional rebind and
         * publish happen in one UIM call. On any failure the session is left
         * completely unchanged (manager/page/handles/lock/revision/reload_requested/
         * retired intact); we only release the staged result exactly once.
         * 中文：单入口原子提交：revision 门控、事务化 rebind 与 publish 一次完成；失败时 session
         * 完全未改，只释放暂存一次。 */
        rc = uim_runtime_session_reload_commit(ctx->session, ctx->staged_expected_rev,
                                              new_mgr, new_page, new_root, &ack);
        if (rc != uim_OK || ack.status != uim_ACK_ACCEPTED) {
            ctx->reload_rejected++;
            fprintf(stderr, "player: reload commit rejected (rc=%d status=%d), keeping old\n",
                    (int)rc, (int)ack.status);
            player_reload_release_staged(ctx);
            return;
        }

        /* Success: swap Host-owned handles; rebind retired the old manager into
         * the fence queue. */
        ctx->manager = new_mgr;
        ctx->layout_doc = new_doc;
        ctx->page = new_page;
        ctx->root = new_root;
        snprintf(ctx->project_root, sizeof(ctx->project_root), "%s", ctx->staged_root_path);
        snprintf(ctx->project_name, sizeof(ctx->project_name), "%s", ctx->staged_name);

        /* The old layout document is a Host-owned parse artifact, released here. */
        uim_layout_document_destroy(old_doc);

        /* Non-consuming peek: the Editor owns the consume/clear. */
        ctx->external_reload_seen = uim_runtime_session_external_reload_requested(ctx->session);

        (void)uim_runtime_begin(ctx->session, ctx->page);

        ctx->staged_manager = NULL;
        ctx->staged_doc = NULL;
        ctx->staged_page = uim_PAGE_INVALID;
        ctx->staged_root = uim_NODE_INVALID;
        ctx->staged_prepared = false;
        ctx->reload_accepted++;
    }
}
