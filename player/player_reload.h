/* GL-free hot-reload controller for the player.
 *
 * This unit owns the project-file watcher state machine and the two-stage reload
 * transaction (parse/prepare -> frame-boundary publish/rebind/drain) that the
 * PlayerModule drives every frame. It deliberately has no renderer, window or
 * scene dependency so the same controller can be exercised by a headless test.
 *
 * Lifecycle notes:
 *  - the controller holds weak references to the authoritative session / manager
 *    / layout document; the module owns those objects.
 *  - a parsed-but-uncommitted staged manager/document are owned by the controller
 *    until committed or released.
 *  - the retired old manager is released by the session retire-release callback
 *    after drain_fence; the old layout document is released by the module.
 * 中文：player 的 GL-free 热重载控制器。持有工程文件监视状态机与两阶段重载事务
 * （解析/prepare -> 帧边界 publish/rebind/drain），PlayerModule 每帧驱动。本单元不依赖渲染器、
 * 窗口或场景，以便无头测试复用同一控制器。控制器对 session/manager/文档仅持弱引用；
 * 未提交的暂存 manager/文档由控制器持有；退役旧 manager 经 session 回调在 drain 后释放，
 * 旧布局文档由模块释放。
 */
#ifndef PLAYER_RELOAD_H
#define PLAYER_RELOAD_H

#include <stdbool.h>
#include <stdint.h>

#include "uim_runtime_session.h"
#include "uim_component_manager.h"
#include "uim_layout_document.h"
#include "uim_page_view.h"
#include "uim_project.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Debounce window: a changed file must stay stable this long (measured from the
 * LAST change) before the reload fires. 中文：防抖窗口：自最后一次变化起稳定该时长后才触发。 */
#define PLAYER_RELOAD_DEBOUNCE_NS (120ull * 1000000ull)

/* Snapshot signature of the watched project file. `mtime_ns` is a high-resolution
 * timestamp (FILETIME 100ns units on Windows, st_mtim.tv_nsec on POSIX) used only
 * as a secondary hint; change detection is decided by `content_hash` (FNV-1a 64 of
 * the file bytes) combined with `size`, so a same-second, same-length content edit
 * is still detected, while a touch that leaves content identical does not reparse.
 * 中文：被监视工程文件的签名。mtime_ns 为高精度时间戳（次要提示）；变更判定以内容哈希
 * （FNV-1a 64）+ 大小为准，同秒等长改字仍可检出，touch 内容不变不重复解析。 */
typedef struct ReloadFileSig {
    uint64_t mtime_ns;
    uint64_t size;
    uint64_t content_hash;
} ReloadFileSig;

typedef struct PlayerReloadCtx {
    /* Authoritative host-owned references (weak; owned by the module). */
    UIM_RuntimeSession *session;
    UIM_ComponentManager *manager;
    uim_LayoutDocument *layout_doc;
    uim_PageId page;
    uim_NodeId root;
    const char *project_path; /* borrowed, module-owned */
    char project_root[UIR_PROJECT_PATH_CAP];
    char project_name[UIR_PROJECT_NAME_CAP];

    /* Watcher state (content hash + size, debounced, deduplicated). */
    ReloadFileSig watch_sig;
    ReloadFileSig watch_pending; /* signature that currently arms the pending reload. */
    bool watch_have_baseline;
    bool watch_armed;
    bool watch_was_missing; /* baseline dropped because the file was gone */
    uint64_t watch_arm_ns;

    /* Monotonically increasing host fence value for the current frame. Retired
     * resources are not released until their fence has reached this value.
     * 中文：宿主每帧单调递增 fence；退役资源在 fence 到达本值前不释放。 */
    uint64_t current_fence;

    /* Staged parse result: parsed but not yet committed. */
    UIM_ComponentManager *staged_manager;
    uim_LayoutDocument *staged_doc;
    uim_PageId staged_page;
    uim_NodeId staged_root;
    char staged_root_path[UIR_PROJECT_PATH_CAP];
    char staged_name[UIR_PROJECT_NAME_CAP];
    bool staged_prepared;
    /* Revision captured at parse time; handed to the atomic commit so a stale
     * reload is rejected (CONFLICT) by the session. 中文：解析时记录的 revision，提交时交给
     * 原子 commit，陈旧重载由 session 判为 CONFLICT。 */
    uint64_t staged_expected_rev;

    /* Diagnostics / test seam counters. */
    int reload_attempts;
    int reload_accepted;
    int reload_rejected;
    int reload_failed;
    bool external_reload_seen;
} PlayerReloadCtx;

/* Zero the controller; the caller then binds session/manager/doc/path before use. */
void player_reload_init(PlayerReloadCtx *ctx);

/* Release any staged parse result; current authoritative objects are untouched. */
void player_reload_release_staged(PlayerReloadCtx *ctx);

/* Register the retire-release callback on the session so a retired manager is
 * destroyed after drain_fence. 中文：在 session 上登记退役释放回调，drain 后销毁退役 manager。 */
void player_reload_bind_session(PlayerReloadCtx *ctx);

/* Compute the file signature (high-resolution mtime + size + FNV-1a 64 content
 * hash). Returns false if the file cannot be opened/stat'd (caller marks missing).
 * 中文：计算文件签名（高精度 mtime + 大小 + FNV-1a64 内容哈希）；打不开/无法 stat 返回 false。 */
bool player_reload_file_signature(const char *path, ReloadFileSig *out_sig);

/* Watcher decision (pure state machine). `exists` reports the stat result; when
 * the file is gone the baseline resets for a full rescan, and its later reappearance
 * forces one complete parse/validate/prepare. A debounced change (hash/size)
 * triggers one parse/prepare pass; the debounce timer restarts on every further
 * change. Returns true when a reload fired this call.
 * 中文：监视决策（纯状态机）。文件丢失重置基准全量重扫，重现后强制一次完整解析；防抖后的
 * 内容变化触发一次解析，每次新变化都重置防抖计时。本次触发重载返回 true。 */
bool player_reload_watcher_poll(PlayerReloadCtx *ctx, uint64_t now_ns,
                                bool exists, const ReloadFileSig *sig);

/* Force an explicit rescan: drop the baseline so the next poll treats the file as
 * reappeared. 轮询模型说明：本控制器是单文件签名轮询，不存在真实目录 watch，也没有监视条目
 * 溢出计数；本函数是显式重扫入口（对应目录重扫/重载场景的测试接缝），并非已实现的真实溢出路径。
 * 中文：强制显式重扫：丢弃基准，下次 poll 按重现处理。 */
void player_reload_force_rescan(PlayerReloadCtx *ctx);

/* Phase 1: parse `project_path` into a staged manager/document and capture the
 * current session revision for the atomic commit. A FAILED parse keeps the old
 * document; the staged result is held until the frame-boundary commit.
 * 中文：阶段一：解析工程到暂存 manager/文档，并记录当前 session revision。解析失败保旧；
 * 暂存结果留待帧边界提交。 */
void player_reload_parse_and_prepare(PlayerReloadCtx *ctx);

/* Per-frame fence drain (runs unconditionally, independent of any staged reload):
 * drain the view's retired texture queue at the current frame fence and the
 * session retired-resource queue. Retired entries whose fence has not reached the
 * current value stay queued; entries past the fence are released once.
 * 中文：每帧 fence 排空（与是否有暂存重载无关，无条件执行）：按当前帧 fence 排空视图退役纹理队列
 * 与 session 退役资源队列；未到期项保留，到期项释放一次。 */
void player_reload_drain(PlayerReloadCtx *ctx, UIPageView *view);

/* Phase 2: commit the staged result at the frame boundary through the single
 * atomic session entry (`uim_runtime_session_reload_commit`): transactional
 * rebind + publish in one call; any failure leaves the session unchanged and the
 * staged result is released once here. Fence draining lives in player_reload_drain
 * (per frame), not here. `view` may be NULL. No-op when nothing is staged.
 * 中文：阶段二：帧边界经单入口原子 API 提交暂存结果：rebind+publish 一次完成；失败时 session 完全未改，
 * 暂存只释放一次。fence 排空在每帧 player_reload_drain，不在本函数内。view 可空；无暂存则空操作。 */
void player_reload_commit(PlayerReloadCtx *ctx, UIPageView *view);

#ifdef __cplusplus
}
#endif

#endif /* PLAYER_RELOAD_H */
