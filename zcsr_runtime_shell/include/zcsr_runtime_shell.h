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
 * zcsr_runtime_shell does not own page content. If
 * ZCSR_RUNTIME_WITH_SETTINGS_PAGE is enabled, the shell may link the UIM
 * page manager and expose a settings overlay; otherwise the shell has no
 * page-manager dependency and the SETTINGS entry is absent.
 * 中文对照：可选 settings/page-manager 所有权：zcsr_runtime_shell 不拥有 page 内容。启用
 * ZCSR_RUNTIME_WITH_SETTINGS_PAGE 时，shell 可链接 UIM page manager 并暴露 settings overlay；
 * 否则 shell 不依赖 page-manager，也没有 SETTINGS 入口。 */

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
/* Read-only test hooks for the settings overlay. They expose no second UIM
 * state; they read the shell-owned settings instance built for the overlay.
 * 中文：设置 overlay 的只读测试钩子；不暴露第二份 UIM 状态，只读取 shell 拥有、为 overlay
 * 构建的设置实例。 */
bool zcsr_runtime_shell_test_settings_open(void);
int  zcsr_runtime_shell_test_settings_tab(void);
int  zcsr_runtime_shell_test_settings_last_key(void);
int  zcsr_runtime_shell_test_settings_video_value(int index);
void zcsr_runtime_shell_test_settings_set_video_value(int index, int value);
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
