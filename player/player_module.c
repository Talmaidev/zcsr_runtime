#include "uim_project.h"
#include "uim_component_registry.h"
#include "uim_runtime_session.h"
#include "uim_layout_document.h"
#include "uim_page_render.h"
#include "uim_component_runtime.h"
#include "uim_page_view.h"
#include "uim_input_scale.h"
#include "zcsr_ui_page_manager/page_manager.h"
#include "zcsr_runtime_shell.h"
#include "player_reload.h"

#include "zcsr/clock.h"
#include "zcsr_runtime_config.h"

#include "zcsr/gl_render.h"
#include "zcsr/image.h"
#include "zcsr/input_ext.h"
#include "zcsr/platform.h"
#include "zcsr/scene.h"
#include "zcsr/scene_io.h"
#include "zcsr/scene_render.h"
#include "zcsr/scene_submit.h"
#include "zcsr/window_event.h"

#include <math.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#if defined(_WIN32)
#  include <windows.h>
static void player_sleep_ms(int ms) { Sleep((DWORD)ms); }
#else
#  include <unistd.h>
static void player_sleep_ms(int ms) { usleep((useconds_t)(ms * 1000)); }
#endif

#define PLAYER_WIN_W 1280
#define PLAYER_WIN_H 800
#define PLAYER_MAX_DRAW_NODES 100000

static unsigned char player_renderer_buf[8u * 1024u * 1024u];
static unsigned char player_font_buf[8u * 1024u * 1024u];
static unsigned char player_input_buf[8192];

#define PLAYER_TAB_Y 34.0f
#define PLAYER_TAB_H 22.0f
#define PLAYER_TAB_MIN_W 84.0f

typedef struct PlayerNode {
    uim_NodeId id;
    int32_t z_order;
} PlayerNode;

static int player_node_compare(const void *a, const void *b) {
    const PlayerNode *na = (const PlayerNode *)a;
    const PlayerNode *nb = (const PlayerNode *)b;
    if (na->z_order < nb->z_order) return -1;
    if (na->z_order > nb->z_order) return 1;
    if (na->id < nb->id) return -1;
    if (na->id > nb->id) return 1;
    return 0;
}

static void player_world_pos(const UIM_ComponentManager *manager, uim_NodeId id,
                             float *out_x, float *out_y) {
    float x = 0.0f;
    float y = 0.0f;
    int guard = 0;
    while (id != 0u && guard++ < 128) {
        uim_NodeInfo info;
        if (uim_node_get(manager, id, &info) != uim_OK) break;
        x += info.local_rect.x;
        y += info.local_rect.y;
        id = info.parent_id;
    }
    if (out_x) *out_x = x;
    if (out_y) *out_y = y;
}

static uim_NodeId player_page_root(const UIM_ComponentManager *manager, uim_PageId page) {
    size_t count = 0u;
    size_t i;
    if (uim_page_get_node_count(manager, page, &count) != uim_OK) return uim_NODE_INVALID;
    for (i = 0; i < count; ++i) {
        uim_NodeInfo info;
        if (uim_page_get_node_at(manager, page, i, &info) == uim_OK &&
            info.parent_id == uim_NODE_INVALID) return info.id;
    }
    return uim_NODE_INVALID;
}

static void player_layout(const UIM_ComponentManager *manager, uim_PageId page, uim_NodeId root,
                          int win_w, int win_h, float *out_scale, float *out_offset_x,
                          float *out_offset_y, float *out_base_w, float *out_base_h) {
    uim_NodeInfo root_info;
    float base_w = 1280.0f;
    float base_h = 800.0f;
    float scale;
    float ox = 0.0f;
    float oy = 0.0f;
    (void)page;
    if (uim_node_get(manager, root, &root_info) == uim_OK) {
        if (root_info.local_rect.width > 0.0f && root_info.local_rect.height > 0.0f) {
            base_w = root_info.local_rect.width;
            base_h = root_info.local_rect.height;
        }
        player_world_pos(manager, root, &ox, &oy);
        base_w = root_info.local_rect.width > 0.0f ? root_info.local_rect.width : base_w;
        base_h = root_info.local_rect.height > 0.0f ? root_info.local_rect.height : base_h;
    }
    scale = (float)win_w / base_w;
    if ((float)win_h / base_h < scale) scale = (float)win_h / base_h;
    if (scale <= 0.0f) scale = 1.0f;
    if (out_scale) *out_scale = scale;
    if (out_offset_x) *out_offset_x = ((float)win_w - base_w * scale) * 0.5f;
    if (out_offset_y) *out_offset_y = ((float)win_h - base_h * scale) * 0.5f;
    if (out_base_w) *out_base_w = base_w;
    if (out_base_h) *out_base_h = base_h;
}

static void player_draw_tabs(zcsr_gl_renderer *renderer, const UIM_ComponentManager *manager,
                             uim_PageId active, int win_w) {
    size_t count = 0u;
    size_t i;
    float x = 12.0f;
    if (uim_page_count(manager, &count) != uim_OK) return;
    for (i = 0; i < count; ++i) {
        uim_PageId page = uim_PAGE_INVALID;
        const char *key = NULL;
        float tab_w;
        if (uim_page_get_at(manager, i, &page) != uim_OK) continue;
        (void)uim_page_get_key(manager, page, &key);
        tab_w = PLAYER_TAB_MIN_W + (float)(key ? strlen(key) : 0u) * 6.0f;
        if (x + tab_w > (float)win_w - 8.0f) break;
        zcsr_gl_fill_rect(renderer, x, PLAYER_TAB_Y, tab_w, PLAYER_TAB_H,
                          page == active ? 0.20f : 0.12f,
                          page == active ? 0.30f : 0.16f,
                          page == active ? 0.45f : 0.22f, 1.0f);
        zcsr_gl_draw_rect(renderer, x, PLAYER_TAB_Y, tab_w, PLAYER_TAB_H, 1.0f,
                          0.55f, 0.62f, 0.72f, 0.7f);
        zcsr_gl_draw_text(renderer, key ? key : "page", x + 8.0f, PLAYER_TAB_Y + 4.0f,
                          0.62f, 0.92f, 0.96f, 1.0f, 1.0f);
        x += tab_w + 4.0f;
    }
}

static bool player_tab_click(const UIM_ComponentManager *manager, uim_PageId *page,
                             uim_NodeId *root, float mx, float my, int win_w) {
    size_t count = 0u;
    size_t i;
    float x = 12.0f;
    if (my < PLAYER_TAB_Y || my > PLAYER_TAB_Y + PLAYER_TAB_H) return false;
    if (uim_page_count(manager, &count) != uim_OK) return false;
    for (i = 0; i < count; ++i) {
        uim_PageId candidate = uim_PAGE_INVALID;
        const char *key = NULL;
        float tab_w;
        if (uim_page_get_at(manager, i, &candidate) != uim_OK) continue;
        (void)uim_page_get_key(manager, candidate, &key);
        tab_w = PLAYER_TAB_MIN_W + (float)(key ? strlen(key) : 0u) * 6.0f;
        if (x + tab_w > (float)win_w - 8.0f) break;
        if (mx >= x && mx <= x + tab_w) {
            uim_NodeId candidate_root = player_page_root(manager, candidate);
            if (candidate_root != uim_NODE_INVALID) {
                *page = candidate;
                *root = candidate_root;
                return true;
            }
        }
        x += tab_w + 4.0f;
    }
    return false;
}

static bool player_node_click(UIM_RuntimeSession *session, UIM_ComponentManager *manager,
                              uim_PageId *page, uim_NodeId *root,
                              uim_PageId current_page, uim_NodeId current_root,
                              float mx, float my, int win_w, int win_h) {
    size_t count = 0u;
    size_t i;
    PlayerNode *nodes;
    float scale;
    float offset_x;
    float offset_y;
    float origin_x = 0.0f;
    float origin_y = 0.0f;
    if (uim_page_get_node_count(manager, current_page, &count) != uim_OK || count == 0u ||
        count > PLAYER_MAX_DRAW_NODES) return false;
    player_layout(manager, current_page, current_root, win_w, win_h, &scale, &offset_x,
                  &offset_y, NULL, NULL);
    player_world_pos(manager, current_root, &origin_x, &origin_y);
    /* Hit testing follows the 2D world walk only; 3D billboard projection moved
     * out of the retired UIM runtime bridge. 中文：命中只走 2D world walk；3D billboard 投影已随
     * 退役的 UIM runtime bridge 移除。 */
    nodes = (PlayerNode *)malloc(count * sizeof(*nodes));
    if (!nodes) return false;
    for (i = 0; i < count; ++i) {
        uim_NodeInfo info;
        nodes[i].id = 0u;
        nodes[i].z_order = 0;
        if (uim_page_get_node_at(manager, current_page, i, &info) == uim_OK) {
            nodes[i].id = info.id;
            nodes[i].z_order = info.z_order;
        }
    }
    qsort(nodes, count, sizeof(*nodes), player_node_compare);
    for (i = count; i > 0; --i) {
        uim_NodeInfo info;
        float wx = 0.0f;
        float wy = 0.0f;
        float sx;
        float sy;
        float sw;
        float sh;
        if (nodes[i - 1u].id == 0u ||
            uim_node_get(manager, nodes[i - 1u].id, &info) != uim_OK || !info.visible)
            continue;
        player_world_pos(manager, info.id, &wx, &wy);
        sx = offset_x + (wx - origin_x) * scale;
        sy = offset_y + (wy - origin_y) * scale;
        sw = info.local_rect.width * scale;
        sh = info.local_rect.height * scale;
        if (mx < sx || my < sy || mx > sx + sw || my > sy + sh) continue;
        /* Rule: a node hit with a click trigger settles in place (damage/move/destroy/page-change request). 中文：点中带 click 触发器的节点就地结算（伤害/移动/销毁/切页请求）。 */
        (void)uim_runtime_fire_click(session, current_page, info.id);
        if (info.action_id > 0u) {
            size_t page_count = 0u;
            if (uim_page_count(manager, &page_count) == uim_OK &&
                (size_t)info.action_id <= page_count) {
                uim_PageId next = uim_PAGE_INVALID;
                uim_NodeId next_root;
                if (uim_page_get_at(manager, (size_t)info.action_id - 1u, &next) == uim_OK) {
                    next_root = player_page_root(manager, next);
                    if (next_root != uim_NODE_INVALID) {
                        *page = next;
                        *root = next_root;
                        free(nodes);
                        return true;
                    }
                }
            }
        }
        break;
    }
    free(nodes);
    return false;
}

/* Page-container adapter: the session binds these hooks to the player-owned real
 * zcsr_ui_page_manager instance. Page instances are created/found through the
 * container and destroyed when the session shuts down (DEC-PAGE-CONTAINER-STAY-UIM).
 * 中文：页面容器适配器：session 把这些钩子绑到 player 持有的真实 page manager 实例。页面实例
 * 经容器创建/查找，session 关闭时销毁。 */
static uint64_t player_pm_create(void *user, const char *page_key) {
    zcsr_ui_page_manager *pm = (zcsr_ui_page_manager *)user;
    return (uint64_t)zcsr_ui_page_manager_create(pm, page_key);
}
static bool player_pm_destroy(void *user, uint64_t container_page_id) {
    zcsr_ui_page_manager *pm = (zcsr_ui_page_manager *)user;
    return zcsr_ui_page_manager_destroy(pm, (zcsr_setting_page_id)container_page_id);
}
static bool player_pm_find(void *user, const char *page_key, uint64_t *out_id) {
    zcsr_ui_page_manager *pm = (zcsr_ui_page_manager *)user;
    zcsr_setting_page_id id;
    if (!zcsr_ui_page_manager_find(pm, page_key, &id)) return false;
    *out_id = (uint64_t)id;
    return true;
}
static bool player_pm_set_visible(void *user, uint64_t container_page_id, bool visible) {
    zcsr_ui_page_manager *pm = (zcsr_ui_page_manager *)user;
    return zcsr_ui_page_manager_set_visible(pm, (zcsr_setting_page_id)container_page_id, visible);
}

typedef struct PlayerModule {
    PlayerReloadCtx reload;           /* watcher state + staged parse + transaction counters. */
    UIPageView *view;                 /* per-owner preview view; destroyed before session close. 中文：归属本 player 的预览视图，session 关闭前销毁。 */
    zcsr_ui_page_manager pm;           /* page container instance bound to the session hooks. 中文：绑到 session 钩子的页面容器实例。 */
    bool pm_inited;
    zcsr_scene *scene;
    zcsr_scene_quad_instance *scene_scratch;
    size_t scene_scratch_capacity;
    char document_id[UIR_PROJECT_NAME_CAP];
    uim_InputScale input_scale;
    bool prev_down;
    uint64_t last_ns;
    uint64_t frame_counter;            /* monotonic host fence for the current frame. 中文：当前帧单调递增 fence。 */
    int cw;
    int ch;
    uim_Theme theme;                   /* theme loaded from .zcstheme/theme.ini, bound to the page view. */
} PlayerModule;

/* Launch arguments parsed by zcsr_player_main and consumed by player_module_init
 * after the shell provides the real host DPI (so theme metrics scale once). */
static char player_launch_project_dir[512];
static const char *player_launch_theme_arg;

static bool player_load_scene(PlayerModule *m) {
    unsigned char *scene_bytes = NULL;
    size_t scene_size = 0u;
    zcsr_scene_io_result rc;
    uim_Result urc;

    if (!m || m->reload.project_path == NULL || m->reload.project_path[0] == '\0') return true;
    urc = uir_project_read_scene_bytes(m->reload.project_path, &scene_bytes, &scene_size);
    if (urc == uim_ERR_NOT_FOUND) return true; /* legacy project: no scene slot */
    if (urc != uim_OK || scene_size == 0u) {
        free(scene_bytes);
        fprintf(stderr, "player: scene section read failed rc=%d\n", (int)urc);
        return false;
    }
    m->scene = (zcsr_scene *)calloc(1u, sizeof(*m->scene));
    if (!m->scene) {
        free(scene_bytes);
        return false;
    }
    zcsr_scene_init(m->scene);
    rc = zcsr_scene_io_deserialize((const char *)scene_bytes, scene_size, m->scene);
    free(scene_bytes);
    if (rc != ZCSR_SCENE_IO_OK) {
        fprintf(stderr, "player: scene decode failed rc=%s\n",
                zcsr_scene_io_result_name(rc));
        free(m->scene);
        m->scene = NULL;
        return false;
    }
    m->scene_scratch_capacity = ZCSR_SCENE_MAX_ENTITIES;
    m->scene_scratch = (zcsr_scene_quad_instance *)calloc(
        m->scene_scratch_capacity, sizeof(*m->scene_scratch));
    if (!m->scene_scratch) {
        free(m->scene);
        m->scene = NULL;
        return false;
    }
    return true;
}

static void player_module_release(PlayerModule *m) {
    if (!m) return;
    /* DEC-SHUTDOWN-ORDER: the per-owner view goes first, draining its retired
     * textures / GPU fence while the renderer is still alive. Then the Host
     * registry-owned session shuts down (cancel gestures, resolve pending
     * patches, release lock, stop tick, destroy page instances). The borrowed
     * manager and layout document are released only after the session is gone.
     * 中文：按 DEC-SHUTDOWN-ORDER：先销毁视图（渲染器存活期内排空退役纹理/GPU fence）；再由
     * Host 注册表关闭 session（取消手势、结清 pending patch、释放锁、停 tick、销毁页面实例）；
     * 借用的 manager 与布局文档在 session 消失后才释放。 */
    if (m->view != NULL) {
        uipage_view_destroy(m->view);
        m->view = NULL;
    }
    if (m->document_id[0] != '\0') {
        (void)zcsr_runtime_shell_session_close(m->document_id);
    }
    m->reload.session = NULL;
    player_reload_release_staged(&m->reload);
    if (m->reload.manager != NULL) {
        uim_component_manager_destroy(m->reload.manager);
        m->reload.manager = NULL;
    }
    if (m->reload.layout_doc != NULL) {
        uim_layout_document_destroy(m->reload.layout_doc);
        m->reload.layout_doc = NULL;
    }
    m->pm_inited = false;
    free(m->scene);
    m->scene = NULL;
    free(m->scene_scratch);
    m->scene_scratch = NULL;
}

static bool player_module_init(zcsr_gl_renderer *r, int cw, int ch, void *user) {
    PlayerModule *m = (PlayerModule *)user;
    uim_PageContainerHooks hooks;
    uim_LayoutDiag diags[16];
    size_t diag_count = 0u;
    uim_LayoutReport report;
    uint64_t layout_revision = 0u;
    uim_Result rc;

    if (!m || !m->reload.project_path[0]) return false;

    {
        const char *bound_path = m->reload.project_path;
        player_reload_init(&m->reload);
        m->reload.project_path = bound_path;
    }

    /* Unified load: body + layout section in one pass. A FAILED status rejects
     * the document with structured diagnostics; DEGRADED continues on the
     * fallback path. The persisted layout revision becomes the session's
     * initial revision (never hard-coded 0).
     * 中文：统一加载：主体 + 布局节一次完成。FAILED 拒绝文档并给出结构化诊断；DEGRADED 走兜底
     * 继续。持久化布局修订值作为 session 初始修订值，绝不硬编码 0。 */
    memset(&report, 0, sizeof(report));
    rc = uir_project_load_ex(m->reload.project_path, &m->reload.manager, &m->reload.page, &m->reload.root,
                             m->reload.project_root, sizeof(m->reload.project_root),
                             m->reload.project_name, sizeof(m->reload.project_name),
                             &m->reload.layout_doc, NULL, diags, 16u, &diag_count, &report);
    if (rc != uim_OK || m->reload.manager == NULL) {
        fprintf(stderr, "player: project load failed rc=%d path=%s\n",
                (int)rc, m->reload.project_path);
        goto fail;
    }
    if (report.status == UIM_LAYOUT_FAILED) {
        fprintf(stderr, "player: layout FAILED errors=%zu warnings=%zu path=%s\n",
                report.error_count, report.warning_count, m->reload.project_path);
        for (size_t k = 0u; k < diag_count; ++k)
            fprintf(stderr, "  diag: %s\n", diags[k].message);
        goto fail;
    }
    if (report.status == UIM_LAYOUT_DEGRADED) {
        fprintf(stderr, "player: layout DEGRADED, using fallback\n");
    }

    if (m->reload.layout_doc != NULL)
        layout_revision = uim_layout_document_layout_revision(m->reload.layout_doc);

    if (!player_load_scene(m)) goto fail;

    /* Product layout pass: resolve authored anchors against the root viewport
     * before play snapshot. This mutates only the in-memory project copy; the
     * player never saves it. Editor preview stays authoring-space.
     * 中文：产品 layout pass：在 play snapshot 前根据 root viewport 解析 authored anchor。这只修改
     * 内存中的 project 副本；player 永不保存它。Editor preview 保持 authoring-space。 */
    {
        uim_NodeInfo root_info;
        if (uim_node_get(m->reload.manager, m->reload.root, &root_info) == uim_OK &&
            root_info.local_rect.width > 0.0f && root_info.local_rect.height > 0.0f) {
            (void)uim_page_resolve_layout(m->reload.manager, m->reload.page,
                                          root_info.local_rect.width,
                                          root_info.local_rect.height);
        }
    }

    snprintf(m->document_id, sizeof(m->document_id), "%s",
             m->reload.project_name[0] != '\0' ? m->reload.project_name : m->reload.project_path);

    /* Bind the real page-container instance to the session through the adapter
     * hooks; the Host registry opens/reuses one session for this document.
     * 中文：经适配器钩子把真实页面容器实例绑到 session；Host 注册表为该文档打开/复用一个 session。 */
    zcsr_ui_page_manager_init(&m->pm);
    m->pm_inited = true;
    hooks.user = &m->pm;
    hooks.create_page = player_pm_create;
    hooks.destroy_page = player_pm_destroy;
    hooks.find_page = player_pm_find;
    hooks.set_page_visible = player_pm_set_visible;

    m->reload.session = (UIM_RuntimeSession *)zcsr_runtime_shell_session_open(
        m->document_id, m->reload.manager, layout_revision, &hooks);
    if (m->reload.session == NULL) {
        fprintf(stderr, "player: Host registry session open failed\n");
        goto fail;
    }
    /* Wire the retire-release callback so drain_fence frees the previous manager
     * after the fence drains. 中文：接入退役释放回调，drain_fence 排空后释放旧 manager。 */
    player_reload_bind_session(&m->reload);

    m->view = uipage_view_create();
    if (m->view == NULL) {
        fprintf(stderr, "player: page view create failed\n");
        goto fail;
    }
    {
        float dpi = zcsr_runtime_shell_dpi_scale();
        zcsr_RuntimeConfigStatus theme_status;
        (void)uipage_view_set_dpi_scale(m->view, dpi);
        (void)uim_input_scale_init(&m->input_scale, dpi, 1.0f);
        /* Theme: UIM is the single theme source. Load .zcstheme /
         * legacy theme.ini with the real host DPI once and bind the copy to
         * the page view so the page translator resolves role colors from it.
         * 中文：主题唯一来源为 UIM；以真实主机 DPI 加载 .zcstheme/theme.ini 并绑定到视图，
         * 页面翻译器据此解析语义色角色。 */
        memset(&theme_status, 0, sizeof(theme_status));
        (void)zcsr_runtime_config_init_theme(&m->theme, uim_THEME_DARK, dpi, 16.0f,
                                             player_launch_project_dir, player_launch_theme_arg,
                                             &theme_status);
        (void)uipage_view_set_theme(m->view, &m->theme);
        if (player_launch_theme_arg && player_launch_theme_arg[0] && !theme_status.user_loaded)
            fprintf(stderr, "player: --theme '%s' could not be loaded\n", player_launch_theme_arg);
    }

    if (!zcsr_gl_font_default(r, 16, player_font_buf, sizeof(player_font_buf))) {
        /* Keep built-in bitmap font. 中文：保留内置 bitmap font。 */
    }
    (void)uim_runtime_begin(m->reload.session, m->reload.page);
    m->last_ns = zcsr_clock_now_ns();
    m->cw = cw;
    m->ch = ch;
    return true;

fail:
    player_module_release(m);
    return false;
}

static void player_module_frame(zcsr_gl_renderer *r, int cw, int ch, void *user) {
    PlayerModule *m = (PlayerModule *)user;
    uint64_t now;
    double dt;
    if (!m || !m->reload.session || !m->view || !m->reload.manager || m->reload.page == uim_PAGE_INVALID) return;
    m->cw = cw;
    m->ch = ch;
    /* Re-supply the real host DPI every frame: a DPI change invalidates the
     * view layout/render cache on the next render; the only logical->physical
     * conversion still happens once on the renderer side.
     * 中文：每帧重新供给真实主机 DPI；DPI 变化在下一帧作废视图布局/绘制缓存；逻辑→物理仍只在
     * 渲染器侧转换一次。 */
    {
        float dpi = zcsr_runtime_shell_dpi_scale();
        (void)uipage_view_set_dpi_scale(m->view, dpi);
        (void)uim_input_scale_set_dpi_scale(&m->input_scale, dpi);
    }
    now = zcsr_clock_now_ns();
    dt = (double)(now - m->last_ns) / 1000000000.0;
    m->last_ns = now;
    /* Poll the project file; a debounced change parses a staged document, then the
     * staged result commits at this frame boundary. 中文：轮询工程文件；防抖后解析暂存文档，
     * 暂存结果在本帧边界提交。 */
    {
        ReloadFileSig sig;
        bool exists = player_reload_file_signature(m->reload.project_path, &sig);
        /* Monotonic host fence for this frame: retired resources are kept until the
         * drain sees a fence >= this value. 中文：本帧单调 fence；退役资源保持到 drain 见到不小于本值。 */
        m->reload.current_fence = ++m->frame_counter;
        /* Unconditional per-frame fence drain, independent of any staged reload. */
        player_reload_drain(&m->reload, m->view);
        (void)player_reload_watcher_poll(&m->reload, now, exists, exists ? &sig : NULL);
        player_reload_commit(&m->reload, m->view);
    }
    uim_runtime_tick(m->reload.session, m->reload.page, dt);
    if (m->scene && m->scene->count > 0u && m->scene_scratch) {
        m->scene->camera.view_w = cw;
        m->scene->camera.view_h = ch;
        (void)zcsr_scene_submit(r, m->scene, ZCSR_SCENE_SUBMIT_DISPLAY,
                                m->scene_scratch, m->scene_scratch_capacity,
                                NULL);
    }
    (void)zcsr_page_render(m->view, r, m->reload.manager, m->reload.page, 0, 0, cw, ch,
                            m->reload.project_root);
    player_draw_tabs(r, m->reload.manager, m->reload.page, cw);
    {
        char title[256];
        snprintf(title, sizeof(title), "%s  |  %s  |  close window to exit",
                 m->reload.project_name[0] ? m->reload.project_name : "project",
                 m->reload.project_path);
        zcsr_gl_draw_text(r, title, 12.0f, 10.0f, 0.8f, 0.85f, 0.9f, 0.95f, 1.0f);
    }
}

static void player_module_pointer(int x, int y, uint32_t buttons, uint32_t pressed,
                                  uint32_t released, void *user) {
    PlayerModule *m = (PlayerModule *)user;
    bool down = (buttons & ZCSR_MOUSE_LEFT) != 0u;
    (void)pressed;
    if (!m || !m->reload.session || !m->reload.manager) return;
    /* Input arbitration: an editor-owned or authoring-locked page receives no
     * pointer input; the game loop and rendering continue regardless.
     * 中文：输入仲裁：Editor 持有或被 authoring-lock 的页面不接收指针输入；游戏循环与渲染照常。 */
    if (!uim_runtime_session_input_allowed(m->reload.session, m->reload.page)) return;
    if ((m->prev_down && !down) || released) {
        /* Absolute pointer point: convert physical client pixels to logical
         * units once (only one dpi division; sensitivity applies to deltas).
         * 中文：绝对点位：物理客户端像素只除一次 dpi 换算为逻辑单位；sensitivity 只作用于位移。 */
        float lx = (float)x;
        float ly = (float)y;
        (void)uim_input_scale_point(&m->input_scale, (float)x, (float)y, &lx, &ly);
        uim_PageId page_before = m->reload.page;
        if (!player_tab_click(m->reload.manager, &m->reload.page, &m->reload.root, lx, ly, m->cw))
            (void)player_node_click(m->reload.session, m->reload.manager, &m->reload.page, &m->reload.root,
                                    m->reload.page, m->reload.root, lx, ly, m->cw, m->ch);
        {
            int goto_page = uim_runtime_take_goto_request(m->reload.session);
            if (goto_page > 0) {
                size_t page_count = 0u;
                if (uim_page_count(m->reload.manager, &page_count) == uim_OK &&
                    (size_t)goto_page <= page_count) {
                    uim_PageId next = uim_PAGE_INVALID;
                    if (uim_page_get_at(m->reload.manager, (size_t)goto_page - 1u, &next) == uim_OK) {
                        m->reload.page = next;
                        m->reload.root = player_page_root(m->reload.manager, next);
                    }
                }
            }
        }
        if (m->reload.page != page_before) (void)uim_runtime_begin(m->reload.session, m->reload.page);
    }
    m->prev_down = down;
}


static void player_module_shutdown(zcsr_gl_renderer *r, void *user) {
    PlayerModule *m = (PlayerModule *)user;
    (void)r;
    if (!m) return;
    player_module_release(m);
}

int zcsr_player_main(int argc, char **argv) {
    static PlayerModule module;
    static char project_dir[512];
    zcsr_runtime_shell_module mod;
    const char *theme_arg = NULL;
    int argi;
    for (argi = 1; argi < argc; ++argi) {
        if (strcmp(argv[argi], "--theme") == 0 && argi + 1 < argc) {
            theme_arg = argv[++argi];
        }
    }
    if (argc < 3 || strcmp(argv[1], "--play") != 0 || !argv[2] || !argv[2][0]) {
        fprintf(stderr, "usage: zcsr_player --play <project.uireproj|project.uiproj> [--theme <theme.zcstheme>]\n");
        return 1;
    }
    /* Project directory = dirname of the project path; theme discovery follows
     * zcsr_runtime_config (--theme > user dir > project dir, legacy theme.ini). */
    {
        size_t plen = strlen(argv[2]);
        size_t cut = plen;
        while (cut > 0u && argv[2][cut - 1u] != '/' && argv[2][cut - 1u] != '\\') --cut;
        if (cut > 0u) --cut; /* drop separator */
        if (cut >= sizeof(project_dir)) cut = sizeof(project_dir) - 1u;
        memcpy(project_dir, argv[2], cut);
        project_dir[cut] = '\0';
        if (cut == 0u) { project_dir[0] = '.'; project_dir[1] = '\0'; }
    }
    memcpy(player_launch_project_dir, project_dir, sizeof(player_launch_project_dir));
    player_launch_theme_arg = theme_arg;
    memset(&module, 0, sizeof(module));
    module.reload.project_path = argv[2];
    memset(&mod, 0, sizeof(mod));
    mod.title = "ZCSR Player";
    mod.user = &module;
    mod.init = player_module_init;
    mod.frame = player_module_frame;
    mod.pointer = player_module_pointer;
    mod.shutdown = player_module_shutdown;
    /* The player no longer creates its own window, GL, input pump or main
     * loop: it is a module of the runtime shell, and window lifecycle belongs
     * to zcsr_runtime_shell.
     * 中文：player 不再自建窗口、GL、输入泵和主循环；它是 runtime shell 的一个 module，
     * 窗口生命周期归 zcsr_runtime_shell。 */
    return zcsr_window_game_run(&mod, 1, argc, argv);
}
