#ifndef ZCSR_RUNTIME_SHELL_H
#define ZCSR_RUNTIME_SHELL_H
/* zcsr_runtime_shell.h — single OS-window / main-loop owner.
 *
 * window ownership belongs here, never to a module. A single module is the
 * application itself (editor/player): its title becomes the OS window title and
 * the shell enters it directly. Multiple modules use the neutral home screen
 * with one button per module plus built-in SETTINGS and EXIT.
 * 中文对照：zcsr_runtime_shell.h 是唯一 OS window / main-loop 所有者。window 所有权归这里，
 * 绝不归 module。单 module 即应用本身（editor/player）：其标题成为 OS window 标题，shell 直接
 * 进入它。多 module 使用中性 home screen，每个 module 一个按钮，另加内置 SETTINGS 和 EXIT。
 */
#include "zcsr/gl_render.h"
#include "zcsr/input.h"
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Optional settings/page-manager ownership:
 * zcsr_runtime_shell does not own page content. The UIM page container
 * (zcsr_ui_page_manager) is a base runtime dependency and is linked in every
 * configuration; ZCSR_RUNTIME_WITH_SETTINGS_PAGE only assembles the optional
 * settings overlay.
 * 中文对照：可选 settings/page-manager 所有权：zcsr_runtime_shell 不拥有 page 内容。UIM page
 * container（zcsr_ui_page_manager）是常开基础依赖，所有配置均链接；ZCSR_RUNTIME_WITH_SETTINGS_PAGE
 * 只装配可选 settings overlay。 */

/* Host-owned document-bound RuntimeSession registry.
 *
 * One RuntimeSession per bound document. The Host (player / editor Play host)
 * opens a session when a document is opened and closes it when the document
 * closes or the shell exits. The registry returns non-owning pointers; the
 * caller must not destroy them directly, and a handle becomes invalid once the
 * session is closed.
 * 中文对照：Host 持有的文档绑定 RuntimeSession 注册表。每份绑定文档对应一个 RuntimeSession：
 * 打开文档时由 Host 创建/复用，关闭文档或 shell 退出时关闭。注册表返回非拥有指针；调用方不得直接
 * 销毁，session 关闭后 handle 即失效。 */
struct UIM_RuntimeSession;
struct UIM_ComponentManager;

/* Open (or reuse) the session bound to `document_id`. An existing session for
 * the same id is returned unchanged; no second session is created. `manager`
 * is borrowed (not destroyed by the session); NULL lets the session create its
 * own manager. `page_hooks` is an optional `const uim_PageContainerHooks*`
 * (opaque here) bound to the real Host page-container instance; NULL leaves
 * the session without external page instances. Returns NULL on empty/unknown
 * argument or allocation failure.
 * 中文：打开（或复用）绑定到 `document_id` 的 session；同 id 已存在时原样返回，不创建第二份。
 * `manager` 为借用，session 不销毁它；传 NULL 则 session 自建 manager。`page_hooks` 为可选
 * `const uim_PageContainerHooks*`（此处不透明），绑定到 Host 真实页面容器实例；NULL 表示不接
 * 外部页面实例。空参数或分配失败返回 NULL。 */
struct UIM_RuntimeSession *zcsr_runtime_shell_session_open(const char *document_id,
                                                           struct UIM_ComponentManager *manager,
                                                           uint64_t initial_layout_revision,
                                                           const void *page_hooks);

/* Non-owning lookup by document id; NULL when unknown or argument is NULL/empty.
 * 中文：按 document_id 非拥有查找；未知或参数为 NULL/空串时返回 NULL。 */
struct UIM_RuntimeSession *zcsr_runtime_shell_session_get(const char *document_id);

/* Shut down the session bound to `document_id` and remove it from the active
 * registry. The shut-down session object is retained in a retired set until
 * shutdown_all, so a reopened session cannot recycle its pointer-derived id.
 * Returns true when a session was found and closed, false when unknown or
 * argument is NULL/empty.
 * 中文：关闭绑定到 `document_id` 的 session 并移出活动注册表。已关闭对象暂存退役集，直到
 * shutdown_all，避免重开复用其指针派生的 id。找到并关闭返回 true；未知或参数为 NULL/空串返回 false。 */
bool zcsr_runtime_shell_session_close(const char *document_id);

/* Close every registered session. Idempotent: a second call does nothing.
 * Called by the shell teardown after module shutdown callbacks, before the
 * renderer/window are destroyed.
 * 中文：关闭全部已注册 session。幂等：再次调用不做任何事。shell 退出时在模块关闭回调之后、
 * 渲染器/窗口销毁之前调用。 */
void zcsr_runtime_shell_shutdown_all_sessions(void);

/* Broadcast a window-focus-lost event to every registered session: each active
 * gesture preview is dropped and input ownership is restored (DEC-INPUT-
 * ARBITRATION). 中文：向全部已注册 session 广播窗口失焦事件：丢弃活跃手势预览并恢复输入归属。 */
void zcsr_runtime_shell_session_notify_focus_lost(void);

/* Broadcast a pointer-capture-lost event to every registered session.
 * 中文：向全部已注册 session 广播指针捕获丢失事件。 */
void zcsr_runtime_shell_session_notify_pointer_capture_lost(void);

/* Real host-window DPI scale (physical pixels per logical unit, 96 DPI = 1.0).
 * Modules supply it to every UIPageView on creation and each frame; there is no
 * hard-coded 1.0 in the runtime. 中文：主机窗口真实 DPI 比例（96 DPI = 1.0）。模块在创建视图时
 * 与每帧把它供给各 UIPageView；runtime 内不硬编码 1.0。 */
float zcsr_runtime_shell_dpi_scale(void);

/* Minimum client area in 96-DPI logical units (0 = no minimum). The shell
 * multiplies the request by the real host DPI, applies it to the native surface
 * size limits before the renderer is created and re-applies it while the real
 * DPI changes. It never uses the game dpi_multiplier setting.
 * 中文：最小客户区尺寸（96-DPI 逻辑单位，0=不限制）。shell 按真实宿主 DPI 换算并作用于原生
 * surface 尺寸限制，在创建 renderer 之前应用，并在真实 DPI 变化时重新应用；不使用游戏
 * dpi_multiplier。调用可在 zcsr_runtime_window_run() 之前完成。 */
void zcsr_runtime_shell_set_min_client_logical_size(int w, int h);

/* One pluggable test module = one big button on the home screen.
 * All callbacks may be NULL except frame. r is the shared renderer; cw/ch are
 * the current window client size (module must adapt, resize between frames).
 * 中文对照：一个可插拔 test module 对应 home screen 上的一个大按钮。除 frame 外所有回调可为
 * NULL。r 是共享 renderer；cw/ch 是当前 window client size（module 必须适配，并在帧间响应
 * resize）。 */
typedef struct zcsr_runtime_shell_module {
    const char* title;                                              /* button label. 中文：按钮标签 */
    void* user;                                                     /* module state. 中文：module 状态 */
    bool (*init)(zcsr_gl_renderer* r, int cw, int ch, void* user);  /* lazy, once. 中文：惰性初始化一次 */
    void (*shutdown)(zcsr_gl_renderer* r, void* user);              /* at app exit. 中文：应用退出时 */
    void (*frame)(zcsr_gl_renderer* r, int cw, int ch, void* user); /* one frame. 中文：一帧 */
    bool (*key)(int key, void* user);                /* key press; true = consumed. 中文：按键；true = 已消费 */
    /* Optional pointer callback. pressed/released are this-frame button edges;
     * buttons is the current bitmask. Called only while this module is active.
     * 中文：可选 pointer 回调。pressed/released 是本帧按钮边沿；buttons 是当前 bitmask。仅在
     * 该 module 活动期间调用。 */
    void (*pointer)(int x, int y, uint32_t buttons, uint32_t pressed,
                    uint32_t released, void* user);
    /* Optional UTF-8 text produced by WM_CHAR/WM_IME_CHAR since the previous
     * frame. Editor chrome uses this for Inspector/text fields; player modules
     * may ignore it.
     * 中文：可选 UTF-8 文本，来自上一帧之后的 WM_CHAR/WM_IME_CHAR。Editor chrome 用它处理
     * Inspector/文本字段；player module 可忽略。 */
    void (*text)(const char* utf8, void* user);
    /* Optional close veto: false keeps the window open (e.g. unsaved edits).
     * Called before the shell consumes the OS close request.
     * 中文：可选关闭否决：false 保持 window 打开（例如存在未保存编辑）。在 shell 消费 OS close
     * 请求之前调用。 */
    bool (*close_request)(void* user);
    /* Optional key callback with auto-repeat flag. When present, the shell
     * calls this instead of `key`; repeat=true means a held-key repeat event.
     * Modules that treat shortcuts as single edges should ignore repeat=true.
     * 中文：可选带自动重复标记的按键回调。存在时 shell 优先调用它而不是 `key`；
     * repeat=true 表示按住键产生的重复事件。把快捷键当作单次边沿的模块应忽略 repeat=true。 */
    bool (*key_ex)(int key, bool repeat, void* user);
} zcsr_runtime_shell_module;

/* Boots window/renderer/inputs/settings, runs the single main loop until the
 * user exits, tears everything down. Returns the process exit code.
 * argv is forwarded so "autoquit" runs the headless self-test.
 * 中文：启动 window/renderer/inputs/settings，运行唯一 main loop 直到用户退出，然后销毁所有
 * 资源。返回进程退出码。argv 会透传，使 "autoquit" 可运行 headless 自检。 */
int zcsr_runtime_shell_run(const zcsr_runtime_shell_module* modules, int module_count,
                     int argc, char** argv);

/* Canonical runtime host entry: one OS window, one native window surface, one input pump,
 * one main loop. Game modules, player modules and the editor workspace module
 * all enter through this function. It does not create a second window or a
 * second loop.
 *
 * Naming note: zcsr_window_game_run is the legacy name. It remains as a
 * compatibility call; new code uses the canonical name below.
 * 中文对照：规范 runtime host 入口：一个 OS window、一个 native window surface、一个 input pump、一个 main
 * loop。game module、player module 和 editor workspace module 都通过该函数进入；它不创建第二
 * 个 window 或第二个 loop。命名说明：zcsr_window_game_run 是旧名，保留为兼容调用；新代码使用
 * 下面的规范名。 */
int zcsr_window_game_run(const zcsr_runtime_shell_module* modules, int module_count,
                         int argc, char** argv);

static inline int zcsr_runtime_window_run(const zcsr_runtime_shell_module* modules,
                                          int module_count, int argc, char** argv)
{
    return zcsr_window_game_run(modules, module_count, argc, argv);
}

/* Set the external mouse position (the Editor Runtime updates it through input_ext and passes it to the module). 中文：外部设置鼠标位置，Editor Runtime 用 input_ext 更新后传给模块。 */
void zcsr_runtime_shell_set_mouse_position(int x, int y);

/* Get the current mouse position (used by modules). 中文：获取当前鼠标位置，供模块使用。 */
void zcsr_runtime_shell_get_mouse_position(int* x, int* y);

/* Modules share the shell's own window/renderer; a second OS window is not
 * created. The native window surface is valid only while the shell runs and may be read
 * inside module init/frame/shutdown.
 * 中文：模块共享 shell 自己的窗口和渲染器，不另建第二套 OS window。native window surface 只在 shell
 * 运行期间有效；module init/frame/shutdown 内可读。 */
zcsr_surface* zcsr_runtime_shell_surface(void);

/* Runtime-owned worker pool. Valid only while zcsr_runtime_shell_run is active;
 * modules may submit background work. NULL when the pool could not be created.
 * 中文：Runtime 拥有的 worker 池；仅在 zcsr_runtime_shell_run 活动期间有效，模块可提交后台
 * 工作；池创建失败时为 NULL。 */
typedef struct zcsr_task_scheduler zcsr_task_scheduler;
zcsr_task_scheduler* zcsr_runtime_shell_tasks(void);

/* Modules read keyboard state already pumped by the shell (Ctrl/Shift etc.); no separate input pump is created. 中文：模块读取 shell 已泵过的键盘状态（Ctrl/Shift 等），不另建 input pump。 */
bool zcsr_runtime_shell_key_down(zcsr_keycode key);

/* Test/tool hook: queue one physical key event into the shell's single input
 * ring. It is processed by the normal keyboard routing on the next frame; no
 * second loop or second window is created. Platform backends must use the
 * normal pump, not this entry point.
 * 中文：测试/工具钩子；把一个物理按键事件排入 shell 的单一输入环，下一帧由常规键盘路由
 * 处理，不创建第二循环或第二窗口。平台 backend 必须走常规 pump，不能用这个入口。 */
bool zcsr_runtime_shell_inject_key(zcsr_keycode key, zcsr_key_action action);

#if defined(ZCSR_RUNTIME_WITH_SETTINGS_PAGE)
/* Read-only test hooks for the v2 document-driven settings overlay. They
 * expose no second UIM state; they read the shell-owned settings page and the
 * host-owned business baseline written back through the on_apply callback.
 * 中文：v2 文档驱动设置 overlay 的只读测试钩子；不暴露第二份 UIM 状态，只读取 shell 拥有的
 * 设置页与经 on_apply 回调写回的宿主业务基线。 */
bool   zcsr_runtime_shell_test_settings_open(void);
int    zcsr_runtime_shell_test_settings_tab(void);
bool   zcsr_runtime_shell_test_settings_dirty(void);
double zcsr_runtime_shell_test_settings_dpi_multiplier(void);
double zcsr_runtime_shell_test_settings_master_gain(void);
int    zcsr_runtime_shell_test_settings_apply_count(void);
int    zcsr_runtime_shell_test_settings_output_device_count(void);
int    zcsr_runtime_shell_test_settings_output_device_index(void);
bool   zcsr_runtime_shell_test_settings_output_device_endpoint(int idx, char *out, size_t cap);
/* Test seam: populate the enumerated endpoint list (clamped to the host cap) and
 * push the names into the v2 dropdown; `count` may be up to SHELL_OUTDEV_MAX.
 * 中文：测试接缝：填充枚举端点列表（钳到宿主上限）并把名称写入 v2 下拉。 */
void   zcsr_runtime_shell_test_settings_output_device_inject(const char *const *ids,
                                                             const char *const *names, int count);
/* Result code of the last set_dropdown_options push (uim_OK == 0). 中文：最近一次下拉写入结果码。 */
int    zcsr_runtime_shell_test_settings_output_device_option_rc(void);
/* Drive the v2 Apply stage through the shell-owned page (test seam); the real
 * on_apply dispatch to engine APIs runs exactly as on a button activation.
 * 中文：经 shell 拥有的 v2 页驱动 Apply 阶段（测试接缝）；与按钮激活一样走真实 on_apply 分派。 */
void   zcsr_runtime_shell_test_settings_apply(void);
/* Test seam: dispatch the real v2 setting action for dpi_multiplier (same
 * host_on_apply path as Apply), so tests can verify the multiplier does not
 * change UI DPI scale.
 * 中文：测试接缝：走真实 on_apply 分派设置 dpi_multiplier，验证其不改变 UI DPI。 */
void   zcsr_runtime_shell_test_settings_set_dpi_multiplier(double value);
#endif

/* Modules consume this frame's wheel delta; it is cleared after being read, so one tick settles it once. 中文：模块消费本帧滚轮增量；读取后清零，保证一个 tick 只结算一次。 */
int zcsr_runtime_shell_take_wheel_delta(void);

/* The module requests application exit (for example File→Exit). The shell
 * still performs teardown and destroys the window and modules; before calling
 * it, the module itself owns the unsaved-changes confirmation.
 * 中文：模块请求退出应用（例如 File→Exit）；仍由 shell 收尾并销毁窗口与模块。调用前模块
 * 自己负责未保存确认。 */
void zcsr_runtime_shell_request_exit(void);

#ifdef __cplusplus
}
#endif

#endif /* ZCSR_RUNTIME_SHELL_H */
