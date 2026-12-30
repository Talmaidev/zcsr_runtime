/* zcsr_runtime_shell.c — the single OS-window and main-loop owner.
 *
 * One module = the application itself (editor/player): the shell enters that
 * module directly and uses its title as the OS window title. Multiple modules
 * use the neutral home screen with one button per module plus SETTINGS/EXIT.
 * The shell owns:
 *   - a NORMAL OS window: taskbar icon, Alt-Tab switchable, never topmost, mouse
 *     cursor visible (the platform default native window surface is a topmost fullscreen
 *     overlay; we switch to WINDOWED immediately after create)
 *   - the single main loop and full boot/teardown
 *   - the settings overlay, built on the UIM Page Manager document-driven v2
 *     page: the panel goes through the UIM -> Paint chain (UIPageView); a single
 *     offscreen texture is reused only to composite it at an adjustable opacity.
 *     Apply callbacks dispatch to the real engine audio_mix/platform/surface/gl
 *     APIs; business values are owned by the shell session, never the document.
 *
 * Run with "autoquit" for the headless self-test (home -> module -> toggle ->
 * settings overlay -> close -> exit).
 * 中文对照：zcsr_runtime_shell.c 是唯一 OS-window 和 main-loop 所有者。单 module 即应用本身
 * （editor/player）：shell 直接进入该 module，并把其标题作为 OS window 标题；多 module 使用中性
 * home screen，每个 module 一个按钮，另加 SETTINGS/EXIT。shell 拥有：普通 OS window（任务栏图标、
 * 可 Alt-Tab、绝不置顶、鼠标光标可见；平台默认 native window surface 是置顶全屏 overlay，创建后立即切到
 * WINDOWED）；唯一 main loop 和完整启动/销毁；settings overlay 机制，完全由 shell 内部管理：panel
 * 渲染到离屏纹理（zcsr_gl_set_target），再按可调透明度（Interface tab）composite 回变暗后的 page。
 * 用 "autoquit" 运行 headless 自检（home -> module -> toggle -> settings overlay -> close -> exit）。
 */
#include "zcsr_runtime_shell.h"
#include "zcsr_frame_loop.h"
#include "zcsr_task_scheduler.h"
#include "uim_runtime_session.h"
#if defined(ZCSR_RUNTIME_WITH_SETTINGS_PAGE)
/* Settings page has exactly one implementation: the UIM Page Manager document
 * driven settings page v2. Runtime shell only compiles it when that optional
 * block is selected. 中文：settings page 只有一种实现：UIM Page Manager 文档驱动设置页 v2。
 * Runtime shell 仅在选中该可选块时编译它。 */
#include "zcsr_ui_page_manager/ui_settings_v2.h"
#include "uim_page_view.h"
#endif
#include "zcsr/audio_mix.h"
#include "zcsr/platform.h"
#include "zcsr/gl_render.h"
#include "zcsr/input.h"
#include "zcsr/input_ext.h"
#include "zcsr/window_event.h"

#include "zcsr/clock.h"
#include "zcsr/log.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#if defined(_WIN32)
#  ifndef WIN32_LEAN_AND_MEAN
#    define WIN32_LEAN_AND_MEAN
#  endif
#  include <windows.h>
#else
#  include <unistd.h>
#endif

#define SHELL_W 1280
#define SHELL_H 720
#define SHELL_MAX_MODULES 4

/* Offscreen texture cap for the settings panel (composite source). Windows larger
 * than this get a clamped panel. 1920x1080x4 = 8 MiB of zero-initialized BSS.
 * 中文：settings panel 的离屏纹理上限（composite source）；超过此尺寸的 window 会得到钳制后的
 * panel。1920x1080x4 = 8 MiB 零初始化 BSS。 */
#define SHELL_PANEL_TEX_MAX_W 1920
#define SHELL_PANEL_TEX_MAX_H 1080

/* Shell visual identity: near-black + slate + amber (distinct from the settings panel). 中文：Shell 视觉标识：近黑 + slate + amber，与 settings panel 区分。 */
static const float SHELL_BG[4]     = { 0.020f, 0.022f, 0.030f, 1.0f };
static const float SHELL_BTN[4]    = { 0.090f, 0.100f, 0.130f, 1.0f };
static const float SHELL_BTN_HOV[4]= { 0.160f, 0.150f, 0.110f, 1.0f };
static const float SHELL_ACCENT[4] = { 0.920f, 0.620f, 0.180f, 1.0f };
static const float SHELL_TEXT[4]   = { 0.850f, 0.860f, 0.880f, 1.0f };

/* Forward declarations used by the optional settings dispatch below. 中文：供下方可选
 * 设置分派引用的前置声明。 */
static zcsr_surface*     w_surface;
static zcsr_gl_renderer* w_renderer;

/* ================================================================== */
/*  Optional settings overlay (UIM Page Manager)                       */
/* ================================================================== */
#if defined(ZCSR_RUNTIME_WITH_SETTINGS_PAGE)

/* Host-owned business baseline. Current applied values live here, never in the
 * layout document. The v2 page is seeded from this on init; Apply writes back
 * through the on_apply callback. 中文：宿主业务基线；当前生效值存此，不进布局文档。
 * 初始化时灌入 v2 页，Apply 经 on_apply 回调写回。 */
typedef struct ShellBizSettings {
    double dpi_multiplier;  /* game relative-input gain (settings row); never scales UI DPI */
    double master;          /* 0..100 */
    double music, sfx, voice;
    bool vsync;
    int texture;            /* 0 Low .. 3 Ultra */
    int mode, resolution, display, refresh, output;
    double opacity, dim;   /* percent */
    int apply_count;        /* on_apply dispatches (test observation) */
} ShellBizSettings;

static ShellBizSettings g_biz = {
    .dpi_multiplier = 1.0, .master = 80.0, .music = 60.0, .sfx = 90.0,
    .voice = 100.0, .vsync = true, .texture = 2, .mode = 0, .resolution = 0,
    .display = 0, .refresh = 0, .output = 0, .opacity = 100.0, .dim = 62.0,
    .apply_count = 0,
};

static uim_SettingsPageV2 w_v2_page;
static UIPageView *w_v2_view = NULL;
static zcsr_mixer *w_mixer = NULL;

static const int res_widths[5] = { 1280, 1600, 1920, 2560, 3840 };
static const int res_heights[5] = { 720, 900, 1080, 1440, 2160 };
static const int refresh_hz[6]  = { 60, 75, 120, 144, 165, 240 };

/* Real output-endpoint enumeration for the settings page. Dropdown index 0 is
 * the system Default; indices 1..N map to g_outdev[i-1].id (opaque endpoint id
 * handed back to zcsr_mix_set_output_device). 中文：输出端点真实枚举；下拉 0=系统默认，
 * 1..N 映射 g_outdev[i-1].id，切换时把不透明端点 ID 回传 mixer。 */
#define SHELL_OUTDEV_MAX 32
static zcsr_mix_device_info g_outdev[SHELL_OUTDEV_MAX];
static int g_outdev_count = 0;
/* Result of the last dropdown-options push; uim_OK == 0. 中文：最近一次下拉写入结果码。 */
static int g_outdev_options_rc = (int)uim_OK;

/* Resolve a dropdown index to the endpoint id to hand to the mixer. Index 0 is
 * Default (NULL); out-of-range returns NULL so the caller rejects the choice.
 * 中文：下拉索引 → 端点 ID；0 返回 NULL（默认），越界返回 NULL 供调用方拒绝。 */
static const char *shell_outdev_endpoint_id(int idx) {
    if (idx == 0) return NULL;
    if (idx >= 1 && idx <= g_outdev_count) return g_outdev[idx - 1].id;
    return NULL;
}

/* Re-enumerate the real output endpoints. Backends without enumeration return
 * 0, leaving only the Default option. 中文：重新枚举真实输出端点；不支持枚举的后端返回 0，
 * 仅保留默认项。 */
static void shell_refresh_output_devices(void) {
    int n = zcsr_mix_list_output_devices(g_outdev, SHELL_OUTDEV_MAX);
    g_outdev_count = (n > 0) ? n : 0;
}

/* Push the enumerated endpoint names into the v2 dropdown as owned labels.
 * 中文：把枚举到的端点名写入 v2 下拉（页面自有拷贝）。 */
static void shell_output_devices_into_page(void) {
    int row = uim_settings_page_v2_find_row(&w_v2_page, "audio.output");
    const char *opts[SHELL_OUTDEV_MAX + 1];
    char labels[SHELL_OUTDEV_MAX + 1][64];
    int i;
    int option_count;
    uim_Result rc;
    if (row < 0) { g_outdev_options_rc = (int)uim_ERR_NOT_FOUND; return; }
    opts[0] = "Default";
    for (i = 0; i < g_outdev_count; ++i) {
        snprintf(labels[i + 1], sizeof(labels[i + 1]), "%.63s", g_outdev[i].name);
        opts[i + 1] = labels[i + 1];
    }
    /* Defensive clamp: the Default slot plus enumerated endpoints must not exceed
     * the v2 dropdown option cap. 中文：防御性钳制：默认项+枚举端点不超过下拉选项上限。 */
    option_count = g_outdev_count + 1;
    if (option_count > UIM_SETTINGS_V2_MAX_OPTIONS)
        option_count = UIM_SETTINGS_V2_MAX_OPTIONS;
    rc = uim_settings_page_v2_set_dropdown_options(&w_v2_page, row, opts, option_count);
    g_outdev_options_rc = (int)rc;
    if (rc != uim_OK)
        zcsr_log_write(ZCSR_LOG_LEVEL_ERROR, "shell",
                       "[output] set_dropdown_options failed rc=%d (count=%d)\n",
                       (int)rc, option_count);
}

/* Current dropdown index matching the mixer's requested endpoint. Empty id =
 * system default (index 0); an unmatched id falls back to 0.
 * 中文：与 mixer 当前请求端点一致的下拉索引；空串=默认(0)，未匹配回退 0。 */
static int shell_output_baseline_index(void) {
    const char *cur = (w_mixer != NULL) ? zcsr_mix_get_output_device(w_mixer) : NULL;
    int i;
    if (cur == NULL || cur[0] == '\0') return 0;
    for (i = 0; i < g_outdev_count; ++i)
        if (strcmp(g_outdev[i].id, cur) == 0) return i + 1;
    return 0;
}

static bool host_action_exists(void *user, const char *binding) {
    (void)user;
    return binding != NULL;
}

/* Apply dispatch: map the v2 action binding to the real engine API. The page
 * only carries the action id + pending value; all engine state changes happen
 * here on the host side. 中文：Apply 分派：把 v2 action 接到真实 engine API。页面只携带
 * action 与暂存值；所有引擎状态变更都在宿主侧完成。 */
static void host_on_apply(void *user, const char *action, double value,
                          uim_ValueSource source) {
    (void)user; (void)source;
    if (action == NULL) return;
    g_biz.apply_count++;

    if (strcmp(action, "setting.video.dpi_multiplier") == 0) {
        g_biz.dpi_multiplier = value;
        zcsr_log_write(ZCSR_LOG_LEVEL_INFO, "shell", "[apply] dpi multiplier: %.2f\n", value);
    } else if (strcmp(action, "setting.audio.master_volume") == 0) {
        g_biz.master = value;
        if (w_mixer) zcsr_mix_set_master_gain(w_mixer, (float)(value / 100.0));
        zcsr_log_write(ZCSR_LOG_LEVEL_INFO, "shell", "[apply] master gain: %.0f%%\n", value);
    } else if (strcmp(action, "setting.audio.music_volume") == 0) {
        g_biz.music = value;
        if (w_mixer) zcsr_mix_set_bus_gain(w_mixer, ZCSR_MIX_BUS_MUSIC, (float)(value / 100.0));
        zcsr_log_write(ZCSR_LOG_LEVEL_INFO, "shell", "[apply] music bus: %.0f%%\n", value);
    } else if (strcmp(action, "setting.audio.sfx_volume") == 0) {
        g_biz.sfx = value;
        if (w_mixer) zcsr_mix_set_bus_gain(w_mixer, ZCSR_MIX_BUS_SFX, (float)(value / 100.0));
        zcsr_log_write(ZCSR_LOG_LEVEL_INFO, "shell", "[apply] sfx bus: %.0f%%\n", value);
    } else if (strcmp(action, "setting.audio.voice_volume") == 0) {
        g_biz.voice = value;
        if (w_mixer) zcsr_mix_set_bus_gain(w_mixer, ZCSR_MIX_BUS_VOICE, (float)(value / 100.0));
        zcsr_log_write(ZCSR_LOG_LEVEL_INFO, "shell", "[apply] voice bus: %.0f%%\n", value);
    } else if (strcmp(action, "setting.audio.output_device") == 0) {
        int idx = (int)value;
        const char *endpoint = shell_outdev_endpoint_id(idx);
        if (idx == 0) {
            g_biz.output = 0;
            if (w_mixer) zcsr_mix_set_output_device(w_mixer, NULL);
            zcsr_log_write(ZCSR_LOG_LEVEL_INFO, "shell", "[apply] output device: system default\n");
        } else if (endpoint != NULL) {
            g_biz.output = idx;
            if (w_mixer) zcsr_mix_set_output_device(w_mixer, endpoint);
            zcsr_log_write(ZCSR_LOG_LEVEL_INFO, "shell", "[apply] output device: %s\n",
                           g_outdev[idx - 1].name);
        } else {
            /* Out-of-range: keep the previous committed choice, do not touch the
             * backend. 中文：越界：保留原已提交选择，不改动后端。 */
            zcsr_log_write(ZCSR_LOG_LEVEL_ERROR, "shell",
                           "[apply] output device index %d out of range (count=%d), kept old\n",
                           idx, g_outdev_count);
        }
    } else if (strcmp(action, "setting.video.display") == 0) {
        zcsr_display_info info;
        g_biz.display = (int)value;
        if (zcsr_display_get(g_biz.display, &info)) {
            zcsr_surface_move_to_display(w_surface, info.id);
            zcsr_log_write(ZCSR_LOG_LEVEL_INFO, "shell", "[apply] display: %s\n", info.name);
        }
    } else if (strcmp(action, "setting.video.mode") == 0) {
        zcsr_window_mode wm = ZCSR_WINDOW_WINDOWED;
        g_biz.mode = (int)value;
        if (g_biz.mode == 1) wm = ZCSR_WINDOW_BORDERLESS;
        else if (g_biz.mode == 2) wm = ZCSR_WINDOW_FULLSCREEN;
        zcsr_surface_set_mode(w_surface, wm);
        zcsr_log_write(ZCSR_LOG_LEVEL_INFO, "shell", "[apply] display mode: %d\n", g_biz.mode);
    } else if (strcmp(action, "setting.video.resolution") == 0) {
        int ri = (int)value;
        g_biz.resolution = ri;
        if (ri >= 0 && ri < 5) {
            zcsr_surface_set_client_size(w_surface, res_widths[ri], res_heights[ri]);
            zcsr_log_write(ZCSR_LOG_LEVEL_INFO, "shell", "[apply] resolution: %dx%d\n",
                           res_widths[ri], res_heights[ri]);
        }
    } else if (strcmp(action, "setting.video.refresh") == 0) {
        int hi = (int)value;
        g_biz.refresh = hi;
        if (hi >= 0 && hi < 6) {
            zcsr_display_info rb;
            zcsr_surface_set_refresh_hz(w_surface, refresh_hz[hi]);
            /* Read back the active display refresh for a post-set verification.
             * 中文：设置后回读当前显示器刷新率做复核。 */
            if (zcsr_display_get(g_biz.display, &rb))
                zcsr_log_write(ZCSR_LOG_LEVEL_INFO, "shell", "[apply] refresh: %d Hz (read back %d Hz)\n",
                               refresh_hz[hi], rb.refresh_hz);
            else
                zcsr_log_write(ZCSR_LOG_LEVEL_INFO, "shell", "[apply] refresh: %d Hz\n", refresh_hz[hi]);
        }
    } else if (strcmp(action, "setting.video.vsync") == 0) {
        g_biz.vsync = (value != 0.0);
        zcsr_gl_set_vsync(w_renderer, g_biz.vsync);
        zcsr_log_write(ZCSR_LOG_LEVEL_INFO, "shell", "[apply] vsync: %s\n", g_biz.vsync ? "On" : "Off");
    } else if (strcmp(action, "setting.graphics.texture") == 0) {
        g_biz.texture = (int)value;
        zcsr_gl_set_texture_filter_default(w_renderer, g_biz.texture > 0);
        zcsr_gl_set_texture_quality(w_renderer, g_biz.texture);
        zcsr_log_write(ZCSR_LOG_LEVEL_INFO, "shell", "[apply] texture quality: %d (linear=%s)\n",
                       g_biz.texture, g_biz.texture > 0 ? "LINEAR" : "NEAREST");
    } else if (strcmp(action, "setting.interface.opacity") == 0) {
        g_biz.opacity = value;
    } else if (strcmp(action, "setting.interface.background_dim") == 0) {
        g_biz.dim = value;
    }
}

/* Push the host baseline into the v2 pending rows, then commit once so the
 * committed baseline matches g_biz. The v2 built-in defaults already mirror
 * g_biz, so this path also seeds any future restored/persisted baseline.
 * 中文：把宿主基线灌入 v2 暂存行并一次性提交，使已提交基线与 g_biz 一致。v2 内置默认值已对齐
 * g_biz；该路径同样承接后续恢复/持久化基线。 */
static void seed_settings_page(void) {
    static const struct { const char *id; int kind; double value; } seeds[] = {
        { "video.dpi_multiplier", 0, 1.0 }, /* UI id retained; rendered as mouse sensitivity */
        { "audio.master", 0, 80.0 },
        { "audio.music", 0, 60.0 },
        { "audio.sfx", 0, 90.0 },
        { "audio.voice", 0, 100.0 },
        { "interface.opacity", 0, 100.0 },
        { "interface.dim", 0, 62.0 },
        { "video.mode", 1, 0.0 },
        { "video.resolution", 1, 0.0 },
        { "video.display", 1, 0.0 },
        { "video.refresh", 1, 0.0 },
        { "audio.output", 1, 0.0 },
        { "graphics.texture", 1, 2.0 },
    };
    int r;
    for (r = 0; r < (int)(sizeof(seeds) / sizeof(seeds[0])); ++r) {
        int row = uim_settings_page_v2_find_row(&w_v2_page, seeds[r].id);
        if (row < 0) continue;
        if (seeds[r].kind == 0) (void)uim_settings_page_v2_set_slider(&w_v2_page, row, seeds[r].value);
        else if (seeds[r].kind == 1) {
            int sel = (int)seeds[r].value;
            if (strcmp(seeds[r].id, "audio.output") == 0) sel = g_biz.output;
            (void)uim_settings_page_v2_select(&w_v2_page, row, sel);
        }
    }
    (void)uim_settings_page_v2_apply(&w_v2_page);
}
#endif /* ZCSR_RUNTIME_WITH_SETTINGS_PAGE: v2 overlay state */

/* ================================================================== */
/*  Shell state                                                        */
/* ================================================================== */
/* Renderer state lives in this static buffer; take the size from the engine
 * contract so the renderer growing past a guessed 8 MiB cannot silently turn
 * zcsr_gl_create into a NULL "no renderer" at startup.
 * 中文：renderer state 放在该静态缓冲；尺寸取自 engine contract，避免 renderer 增长超过猜测的
 * 8 MiB 后，启动时静默把 zcsr_gl_create 变成 NULL "no renderer"。 */
static unsigned char renderer_buf[ZCSR_GL_RENDERER_BYTES];
static unsigned char input_buf[4 * 1024];
static unsigned char inputext_buf[8 * 1024];
#if defined(ZCSR_RUNTIME_WITH_SETTINGS_PAGE)
static unsigned char panel_zero[SHELL_PANEL_TEX_MAX_W * SHELL_PANEL_TEX_MAX_H * 4];
#endif

static zcsr_surface*     w_surface  = NULL;
static zcsr_gl_renderer* w_renderer = NULL;
static zcsr_input*       w_input    = NULL;
static zcsr_input_ext*   w_inputext = NULL;

/* Mouse-position bridge for modules (read-only). Lets a module follow the cursor
 * without changing the zcsr_runtime_shell_module callback ABI.
 * 中文：module 的鼠标位置桥（只读）。让 module 能跟随光标，而不改变
 * zcsr_runtime_shell_module 回调 ABI。 */
static int g_runtime_shell_mouse_x = 0;
static int g_runtime_shell_mouse_y = 0;
void zcsr_runtime_shell_get_mouse_position(int* x, int* y) {
    if (x) *x = g_runtime_shell_mouse_x;
    if (y) *y = g_runtime_shell_mouse_y;
}
void zcsr_runtime_shell_set_mouse_position(int x, int y) {
    g_runtime_shell_mouse_x = x;
    g_runtime_shell_mouse_y = y;
}

static int g_runtime_shell_wheel = 0;

zcsr_surface* zcsr_runtime_shell_surface(void) {
    return w_surface;
}

/* The one DPI source for the shell: the native window surface (WM_DPICHANGED on
 * Win32, output scale on Wayland, density on Android), 1.0 at 96 DPI.
 * Layout (settings page), font pixel height and therefore hit-testing all
 * derive from this value. The settings-page dpi_multiplier is deliberately NOT
 * multiplied in here: it is a game relative-input gain only and must never
 * scale UI, fonts or absolute pointer positions (Editor and player views keep
 * using the real host DPI; game relative mouse is multiplied at the runtime /
 * player main loop once a relative-motion path exists).
 * 中文：shell 唯一 DPI 来源：native window surface（Win32 WM_DPICHANGED、Wayland output scale、
 * Android density），96 DPI 时为 1.0。layout（settings page）、字体像素高度以及命中测试都由该值
 * 派生。设置页 dpi_multiplier 有意不再乘进这里：它只是游戏相对输入的灵敏度倍率，不缩放 UI、
 * 字体或绝对指针位置（Editor 与 player 视图继续使用真实宿主 DPI；游戏相对鼠标在 runtime /
 * player 主循环乘倍率）。 */
static float runtime_dpi_scale(void) {
    float dpi = w_surface ? zcsr_surface_get_dpi_scale(w_surface) : 0.0f;
    if (!(dpi > 0.0f)) dpi = 1.0f;
    if (dpi < 0.5f) dpi = 0.5f;
    if (dpi > 4.0f) dpi = 4.0f;
    return dpi;
}

/* Surface focus callback: a lost-focus event drops every active session gesture
 * preview and restores input ownership (DEC-INPUT-ARBITRATION). Repeated OS
 * events are tolerated; the callback must not tear down the surface reentrantly.
 * 中文：表面焦点回调：失焦事件丢弃各 session 活跃手势预览并恢复输入归属。容忍 OS 重复事件；
 * 回调内不得重入销毁表面。 */
static void shell_surface_focus(zcsr_surface* surface, zcsr_focus_event event, void* user) {
    (void)surface;
    (void)user;
    if (event == ZCSR_FOCUS_LOST) {
        zcsr_runtime_shell_session_notify_focus_lost();
    }
}

bool zcsr_runtime_shell_key_down(zcsr_keycode key) {
    if (!w_input) return false;
    return zcsr_input_is_down(w_input, key);
}

bool zcsr_runtime_shell_inject_key(zcsr_keycode key, zcsr_key_action action) {
    if (!w_input) return false;
    return zcsr_input_inject_key(w_input, key, action);
}

int zcsr_runtime_shell_take_wheel_delta(void) {
    int delta = g_runtime_shell_wheel;
    g_runtime_shell_wheel = 0;
    return delta;
}

static bool w_running = true;

void zcsr_runtime_shell_request_exit(void) {
    w_running = false;
}

#if defined(ZCSR_RUNTIME_WITH_SETTINGS_PAGE)
/* Offscreen composite source for the settings panel (opaque content; the adjustable
 * transparency happens at composite time via sprite color alpha).
 * 中文：settings panel 的离屏 composite source（不透明内容；可调透明度在 composite 时通过
 * sprite color alpha 完成）。 */
static zcsr_gl_texture w_panel_tex = 0;
static int w_panel_tex_w = 0;
static int w_panel_tex_h = 0;
#endif

static const zcsr_runtime_shell_module* w_modules = NULL;
static int w_module_count = 0;

typedef struct ShellFrameHost {
    zcsr_gl_renderer* renderer;
    int cw;
    int ch;
} ShellFrameHost;

static ShellFrameHost w_frame_host;
static zcsr_frame_loop* w_frame_loop = NULL;
static zcsr_task_scheduler* w_tasks = NULL;
static int w_min_logical_w = 0, w_min_logical_h = 0;
static int w_min_applied_w = 0, w_min_applied_h = 0;

/* Apply the requested logical client minimum in physical pixels using the real
 * host DPI. Called before renderer creation and every frame after event pump so
 * DPI changes between monitors re-apply the limit without restarting.
 * 中文：按真实宿主 DPI 把逻辑最小客户区换算成物理像素并应用；在 renderer 创建前以及每帧
 * 事件泵之后调用，跨显示器 DPI 变化时无需重启即可重新应用。 */
static void shell_apply_min_client_size(void) {
    float dpi;
    int mw, mh, cw = 0, ch = 0;
    if (!w_surface || w_min_logical_w <= 0 || w_min_logical_h <= 0) return;
    dpi = runtime_dpi_scale();
    mw = (int)((float)w_min_logical_w * dpi + 0.5f);
    mh = (int)((float)w_min_logical_h * dpi + 0.5f);
    if (mw < 1) mw = 1;
    if (mh < 1) mh = 1;
    if (mw != w_min_applied_w || mh != w_min_applied_h) {
        zcsr_surface_set_size_limits(w_surface, mw, mh, 0, 0);
        w_min_applied_w = mw;
        w_min_applied_h = mh;
    }
    zcsr_surface_get_client_size(w_surface, &cw, &ch);
    if (cw > 0 && ch > 0 && (cw < mw || ch < mh)) {
        zcsr_surface_set_client_size(w_surface, cw < mw ? mw : cw, ch < mh ? mh : ch);
    }
}

void zcsr_runtime_shell_set_min_client_logical_size(int w, int h) {
    if (w < 0 || h < 0) return;
    w_min_logical_w = w;
    w_min_logical_h = h;
    w_min_applied_w = 0;
    w_min_applied_h = 0;
    if (!w_surface) return;
    if (w <= 0 || h <= 0) {
        zcsr_surface_set_size_limits(w_surface, 0, 0, 0, 0);
        return;
    }
    shell_apply_min_client_size();
}

/* ================================================================== */
/*  Host-owned document-bound RuntimeSession registry                 */
/* ================================================================== */

#define SHELL_SESSION_MAX 16u
/* Retired slots hold sessions already shut down and removed from the active
 * registry. The UIM session id is derived from the session object pointer, so
 * keeping the shut-down block alive (rather than freeing it at close) prevents a
 * later reopen from recycling the same address and handing back an identical
 * id. Retired blocks are destroyed together with the active registry at
 * shutdown_all. 中文：退役槽位存放已关闭并移出活动注册表的 session。UIM session id 由对象指针
 * 派生；close 时保留已关闭内存块（而非立即释放），可避免后续重开复用同一地址、回退相同 id。
 * 退役块在 shutdown_all 时与活动注册表一并销毁。 */
#define SHELL_RETIRED_MAX 16u
/* Holds a UIR project path (UIR_PROJECT_PATH_CAP 600); ids longer than this are
 * rejected by the caller's id choice, not silently truncated.
 * 中文：容纳 UIR 项目路径（UIR_PROJECT_PATH_CAP 600）；超长 id 应由调用方选择，不在此静默截断。 */
#define SHELL_SESSION_ID_CAP 640u

typedef struct ShellSessionEntry {
    char document_id[SHELL_SESSION_ID_CAP];
    UIM_RuntimeSession *session;
} ShellSessionEntry;

static ShellSessionEntry g_shell_sessions[SHELL_SESSION_MAX];
static ShellSessionEntry g_retired_sessions[SHELL_RETIRED_MAX];

static void shell_retire_session(UIM_RuntimeSession *session) {
    size_t i;
    for (i = 0u; i < SHELL_RETIRED_MAX; ++i) {
        if (g_retired_sessions[i].session == NULL) {
            g_retired_sessions[i].session = session;
            return;
        }
    }
    /* Ring full: destroy the oldest retired block in place. 中文：退役环已满：就地销毁最旧块。 */
    uim_runtime_session_destroy(g_retired_sessions[0].session);
    g_retired_sessions[0].session = NULL;
    for (i = 1u; i < SHELL_RETIRED_MAX; ++i) {
        g_retired_sessions[i - 1u] = g_retired_sessions[i];
    }
    g_retired_sessions[SHELL_RETIRED_MAX - 1u].session = session;
}

static void shell_destroy_retired(void) {
    size_t i;
    for (i = 0u; i < SHELL_RETIRED_MAX; ++i) {
        if (g_retired_sessions[i].session != NULL) {
            uim_runtime_session_destroy(g_retired_sessions[i].session);
            g_retired_sessions[i].session = NULL;
            g_retired_sessions[i].document_id[0] = '\0';
        }
    }
}

static ShellSessionEntry *shell_session_find(const char *document_id) {
    size_t i;
    if (document_id == NULL || document_id[0] == '\0') return NULL;
    for (i = 0u; i < SHELL_SESSION_MAX; ++i) {
        if (g_shell_sessions[i].session != NULL &&
            strcmp(g_shell_sessions[i].document_id, document_id) == 0) {
            return &g_shell_sessions[i];
        }
    }
    return NULL;
}

struct UIM_RuntimeSession *zcsr_runtime_shell_session_open(const char *document_id,
                                                           struct UIM_ComponentManager *manager,
                                                           uint64_t initial_layout_revision,
                                                           const void *page_hooks) {
    ShellSessionEntry *slot = NULL;
    uim_RuntimeSessionConfig cfg;
    UIM_RuntimeSession *session = NULL;
    size_t i;

    if (document_id == NULL || document_id[0] == '\0') return NULL;
    if (strlen(document_id) >= SHELL_SESSION_ID_CAP) return NULL;

    /* Reuse the existing session for this document id; no second session.
     * 中文：复用该 document id 已有的 session，不创建第二份。 */
    {
        ShellSessionEntry *existing = shell_session_find(document_id);
        if (existing != NULL) return existing->session;
    }
    for (i = 0u; i < SHELL_SESSION_MAX; ++i) {
        if (g_shell_sessions[i].session == NULL) { slot = &g_shell_sessions[i]; break; }
    }
    if (slot == NULL) return NULL;

    memset(&cfg, 0, sizeof(cfg));
    cfg.document_id = document_id;
    cfg.initial_layout_revision = initial_layout_revision;
    cfg.manager = (UIM_ComponentManager *)manager;
    cfg.initial_page = uim_PAGE_INVALID;
    cfg.page_hooks = (const uim_PageContainerHooks *)page_hooks;

    if (uim_runtime_session_create(&cfg, &session) != uim_OK || session == NULL) {
        return NULL;
    }
    snprintf(slot->document_id, sizeof(slot->document_id), "%s", document_id);
    slot->session = session;
    return session;
}

struct UIM_RuntimeSession *zcsr_runtime_shell_session_get(const char *document_id) {
    ShellSessionEntry *entry = shell_session_find(document_id);
    return entry == NULL ? NULL : entry->session;
}

bool zcsr_runtime_shell_session_close(const char *document_id) {
    ShellSessionEntry *entry = shell_session_find(document_id);
    if (entry == NULL) return false;
    uim_runtime_session_shutdown(entry->session);
    /* Move the shut-down session to the retired set instead of freeing the
     * block, so a reopened session cannot recycle this pointer-derived id.
     * 中文：已关闭 session 移入退役集而非立即释放，避免重开复用该指针派生的 id。 */
    shell_retire_session(entry->session);
    entry->session = NULL;
    entry->document_id[0] = '\0';
    return true;
}

void zcsr_runtime_shell_shutdown_all_sessions(void) {
    size_t i;
    for (i = 0u; i < SHELL_SESSION_MAX; ++i) {
        if (g_shell_sessions[i].session != NULL) {
            uim_runtime_session_shutdown(g_shell_sessions[i].session);
            uim_runtime_session_destroy(g_shell_sessions[i].session);
            g_shell_sessions[i].session = NULL;
            g_shell_sessions[i].document_id[0] = '\0';
        }
    }
    shell_destroy_retired();
}

void zcsr_runtime_shell_session_notify_focus_lost(void) {
    size_t i;
    for (i = 0u; i < SHELL_SESSION_MAX; ++i) {
        if (g_shell_sessions[i].session != NULL) {
            (void)uim_edit_on_focus_lost(g_shell_sessions[i].session);
        }
    }
}

void zcsr_runtime_shell_session_notify_pointer_capture_lost(void) {
    size_t i;
    for (i = 0u; i < SHELL_SESSION_MAX; ++i) {
        if (g_shell_sessions[i].session != NULL) {
            (void)uim_edit_on_pointer_capture_lost(g_shell_sessions[i].session);
        }
    }
}

float zcsr_runtime_shell_dpi_scale(void) {
    return runtime_dpi_scale();
}

static bool shell_frame_init(void* host, void* user) {
    ShellFrameHost* h = (ShellFrameHost*)host;
    const zcsr_runtime_shell_module* m = (const zcsr_runtime_shell_module*)user;
    if (h == NULL || m == NULL) return false;
    if (m->init == NULL) return true;
    return m->init(h->renderer, h->cw, h->ch, m->user);
}

static bool shell_frame_tick(void* host, double dt, void* user) {
    ShellFrameHost* h = (ShellFrameHost*)host;
    const zcsr_runtime_shell_module* m = (const zcsr_runtime_shell_module*)user;
    (void)dt;
    if (h == NULL || m == NULL) return false;
    if (m->frame != NULL) m->frame(h->renderer, h->cw, h->ch, m->user);
    return true;
}

static void shell_frame_shutdown(void* host, void* user) {
    ShellFrameHost* h = (ShellFrameHost*)host;
    const zcsr_runtime_shell_module* m = (const zcsr_runtime_shell_module*)user;
    if (h == NULL || m == NULL || m->shutdown == NULL) return;
    m->shutdown(h->renderer, m->user);
}

zcsr_task_scheduler* zcsr_runtime_shell_tasks(void) {
    return w_tasks;
}

static int  w_active_module = -1;   /* -1 = home screen */
static bool w_settings_open = false;
static int  w_cw = SHELL_W, w_ch = SHELL_H;
static int  w_startup_w = SHELL_W, w_startup_h = SHELL_H;
static unsigned char w_prev_mouse_buttons = 0;
static bool w_autoquit = false;
static int  w_frame = 0;

/* Settings overlay geometry: panel occupies the main window (margins), clamped to
 * the offscreen texture cap. Same layout everywhere (render, mouse, resize).
 * 中文：settings overlay geometry：panel 占用主 window（留边距），并钳制到离屏纹理上限。render、
 * mouse、resize 各处使用同一 layout。 */
#if defined(ZCSR_RUNTIME_WITH_SETTINGS_PAGE)
static void layout_settings_overlay(int* px, int* py, int* pw, int* ph) {
    int w = w_cw - 80;
    int h = w_ch - 100;
    if (w > SHELL_PANEL_TEX_MAX_W) w = SHELL_PANEL_TEX_MAX_W;
    if (h > SHELL_PANEL_TEX_MAX_H) h = SHELL_PANEL_TEX_MAX_H;
    if (w < 320) w = 320;
    if (h < 200) h = 200;
    *pw = w;
    *ph = h;
    *px = (w_cw - w) / 2;
    *py = (w_ch - h) / 2;
}
#endif

/* Home-screen big buttons: modules, then optional SETTINGS, then EXIT. 中文：Home screen 大按钮：先 module，再可选 SETTINGS，最后 EXIT。 */
#if defined(ZCSR_RUNTIME_WITH_SETTINGS_PAGE)
static int home_button_count(void) { return w_module_count + 2; }
#else
static int home_button_count(void) { return w_module_count + 1; }
#endif

static void home_button_rect(int index, float* x, float* y, float* bw, float* bh) {
    *x = 90.0f;
    *y = 150.0f + (float)index * 82.0f;
    *bw = 360.0f;
    *bh = 64.0f;
}

static bool point_in_rect(int px, int py, float x, float y, float bw, float bh) {
    float fx = (float)px;
    float fy = (float)py;
    return fx >= x && fx <= x + bw && fy >= y && fy <= y + bh;
}

/* Back button shown while a module page is active. 中文：module page 活动时显示返回按钮。 */
static void home_back_rect(float* x, float* y, float* bw, float* bh) {
    *x = 12.0f;
    *y = 10.0f;
    *bw = 110.0f;
    *bh = 30.0f;
}

/* ================================================================== */
/*  Settings apply / reset / overlay open-close                        */
/* ================================================================== */
#if defined(ZCSR_RUNTIME_WITH_SETTINGS_PAGE)
/* Makes sure the offscreen panel texture exists at the overlay layout size. 中文：确保离屏 panel texture 按 overlay layout 尺寸存在。 */
static void panel_tex_ensure(void) {
    int px, py, pw, ph;
    layout_settings_overlay(&px, &py, &pw, &ph);
    if (pw * ph * 4 > (int)sizeof(panel_zero)) return; /* layout guarantees the cap */
    if (w_panel_tex != 0 && w_panel_tex_w == pw && w_panel_tex_h == ph) return;
    if (w_panel_tex == 0) {
        w_panel_tex = zcsr_gl_texture_create(w_renderer, panel_zero, pw, ph);
        if (w_panel_tex != 0) zcsr_gl_texture_filter(w_renderer, w_panel_tex, true);
    } else if (!zcsr_gl_texture_upload(w_renderer, w_panel_tex, panel_zero, pw, ph)) {
        return;
    }
    if (w_panel_tex != 0) {
        w_panel_tex_w = pw;
        w_panel_tex_h = ph;
    }
}

static void open_settings_overlay(void) {
    int px, py, pw, ph;
    layout_settings_overlay(&px, &py, &pw, &ph);
    uim_settings_page_v2_set_bounds(&w_v2_page, px, py, pw, ph);
    uim_settings_page_v2_set_dpi_scale(&w_v2_page, runtime_dpi_scale());
    panel_tex_ensure();
    w_settings_open = true;
    zcsr_log_write(ZCSR_LOG_LEVEL_INFO, "shell", "[shell] settings open\n");
}

static void close_settings(bool apply) {
    if (apply) (void)uim_settings_page_v2_apply(&w_v2_page);
    else (void)uim_settings_page_v2_cancel(&w_v2_page);
    w_settings_open = false;
    zcsr_log_write(ZCSR_LOG_LEVEL_INFO, "shell", "[shell] settings closed (%s)\n", apply ? "applied" : "cancelled");
}

static void reset_settings_page(void) {
    (void)uim_settings_page_v2_reset(&w_v2_page);
}

/* Map the engine keycode to the neutral v2 page key code. 中文：把 engine keycode 映射到
 * v2 页面中性按键码。 */
static uim_SettingsPageKey map_settings_key(zcsr_keycode key) {
    switch (key) {
        case ZCSR_KEY_ARROW_UP:     return UIM_SETTINGS_KEY_UP;
        case ZCSR_KEY_ARROW_DOWN:   return UIM_SETTINGS_KEY_DOWN;
        case ZCSR_KEY_ARROW_LEFT:   return UIM_SETTINGS_KEY_LEFT;
        case ZCSR_KEY_ARROW_RIGHT:  return UIM_SETTINGS_KEY_RIGHT;
        case ZCSR_KEY_ENTER:  return UIM_SETTINGS_KEY_ENTER;
        case ZCSR_KEY_ESCAPE:  return UIM_SETTINGS_KEY_ESCAPE;
        case ZCSR_KEY_TAB:    return UIM_SETTINGS_KEY_TAB;
        default:              return UIM_SETTINGS_KEY_ENTER;
    }
}

bool zcsr_runtime_shell_test_settings_open(void) {
    return w_settings_open;
}

int zcsr_runtime_shell_test_settings_tab(void) {
    return w_settings_open ? uim_settings_page_v2_active_tab(&w_v2_page) : -1;
}

bool zcsr_runtime_shell_test_settings_dirty(void) {
    return uim_settings_page_v2_is_dirty(&w_v2_page);
}

double zcsr_runtime_shell_test_settings_dpi_multiplier(void) {
    return g_biz.dpi_multiplier;
}

void zcsr_runtime_shell_test_settings_set_dpi_multiplier(double value) {
    host_on_apply(NULL, "setting.video.dpi_multiplier", value, (uim_ValueSource)0);
}

double zcsr_runtime_shell_test_settings_master_gain(void) {
    return g_biz.master;
}

int zcsr_runtime_shell_test_settings_apply_count(void) {
    return g_biz.apply_count;
}

/* Number of real enumerated output endpoints (excluding the system Default slot
 * at index 0); total dropdown options = this count + 1. 中文：真实枚举端点数量（不含默认槽）；
 * 下拉总选项 = 数量 + 1。 */
int zcsr_runtime_shell_test_settings_output_device_count(void) {
    return g_outdev_count;
}

/* Committed output-device dropdown index (0 = system default). 中文：已提交输出设备下拉索引。 */
int zcsr_runtime_shell_test_settings_output_device_index(void) {
    return g_biz.output;
}

/* Copy the endpoint id mapped to a dropdown index into `out` (empty string for
 * Default). Returns false on out-of-range / NULL buffer. 中文：拷贝索引映射的端点 ID；
 * 默认项为空串，越界返回 false。 */
bool zcsr_runtime_shell_test_settings_output_device_endpoint(int idx, char *out, size_t cap) {
    const char *ep;
    if (out == NULL || cap == 0) return false;
    ep = shell_outdev_endpoint_id(idx);
    if (ep == NULL) { out[0] = '\0'; return idx == 0; }
    snprintf(out, cap, "%s", ep);
    return true;
}

void zcsr_runtime_shell_test_settings_output_device_inject(const char *const *ids,
                                                           const char *const *names, int count) {
    int i, n;
    if (ids == NULL || names == NULL || count <= 0) return;
    n = (count > SHELL_OUTDEV_MAX) ? SHELL_OUTDEV_MAX : count;
    g_outdev_count = n;
    for (i = 0; i < n; ++i) {
        snprintf(g_outdev[i].id, sizeof(g_outdev[i].id), "%s", ids[i] != NULL ? ids[i] : "");
        snprintf(g_outdev[i].name, sizeof(g_outdev[i].name), "%.127s",
                 names[i] != NULL ? names[i] : "");
        g_outdev[i].is_default = 0;
    }
    shell_output_devices_into_page();
}

int zcsr_runtime_shell_test_settings_output_device_option_rc(void) {
    return g_outdev_options_rc;
}

void zcsr_runtime_shell_test_settings_apply(void) {
    if (w_settings_open) (void)uim_settings_page_v2_apply(&w_v2_page);
}
#endif /* ZCSR_RUNTIME_WITH_SETTINGS_PAGE: v2 open/close/test hooks */

/* ================================================================== */
/*  Rendering: home screen / module chrome / settings overlay          */
/* ================================================================== */
static void draw_button(zcsr_gl_renderer* r, float x, float y, float bw, float bh,
                        const char* text, bool hovered) {
    zcsr_gl_fill_rect(r, x, y, bw, bh,
                      hovered ? SHELL_BTN_HOV[0] : SHELL_BTN[0],
                      hovered ? SHELL_BTN_HOV[1] : SHELL_BTN[1],
                      hovered ? SHELL_BTN_HOV[2] : SHELL_BTN[2], 1.0f);
    /* accent stripe on the left edge. 中文：左边缘 accent stripe。 */
    zcsr_gl_fill_rect(r, x, y, 6.0f, bh,
                      SHELL_ACCENT[0], SHELL_ACCENT[1], SHELL_ACCENT[2], hovered ? 1.0f : 0.65f);
    zcsr_gl_draw_text(r, text, x + 26.0f, y + bh * 0.5f - 8.0f, 2.0f,
                      SHELL_TEXT[0], SHELL_TEXT[1], SHELL_TEXT[2], 1.0f);
}

static void render_home(zcsr_gl_renderer* r, int mx, int my) {
    int i;
    int total = home_button_count();
    zcsr_gl_draw_text(r, "ZCSR // INTEGRATION SHELL", 24.0f, 48.0f, 2.4f,
                      SHELL_ACCENT[0], SHELL_ACCENT[1], SHELL_ACCENT[2], 1.0f);
    zcsr_gl_draw_text(r, "Runtime host: single window, surface and main loop",
                      24.0f, 84.0f, 1.0f,
                      0.45f, 0.47f, 0.52f, 1.0f);

    for (i = 0; i < total; ++i) {
        float x, y, bw, bh;
        const char* text;
        bool hovered;
        home_button_rect(i, &x, &y, &bw, &bh);
        if (i < w_module_count) text = w_modules[i].title;
#if defined(ZCSR_RUNTIME_WITH_SETTINGS_PAGE)
        else if (i == w_module_count) text = "SETTINGS";
#endif
        else text = "EXIT";
        hovered = w_settings_open ? false : point_in_rect(mx, my, x, y, bw, bh);
        draw_button(r, x, y, bw, bh, text, hovered);
    }

#if defined(ZCSR_RUNTIME_WITH_SETTINGS_PAGE)
    zcsr_gl_draw_text(r,
        "click a category | S: settings | ESC: quit",
        24.0f, (float)w_ch - 26.0f, 1.0f, 0.42f, 0.44f, 0.48f, 1.0f);
#else
    zcsr_gl_draw_text(r,
        "click a category | ESC: quit",
        24.0f, (float)w_ch - 26.0f, 1.0f, 0.42f, 0.44f, 0.48f, 1.0f);
#endif
}

static void render_module_chrome(zcsr_gl_renderer* r, int mx, int my, int module_index) {
    float x, y, bw, bh;
    bool hovered;
    home_back_rect(&x, &y, &bw, &bh);
    hovered = w_settings_open ? false : point_in_rect(mx, my, x, y, bw, bh);
    zcsr_gl_fill_rect(r, x, y, bw, bh,
                      hovered ? SHELL_BTN_HOV[0] : SHELL_BTN[0],
                      hovered ? SHELL_BTN_HOV[1] : SHELL_BTN[1],
                      hovered ? SHELL_BTN_HOV[2] : SHELL_BTN[2], 1.0f);
    zcsr_gl_draw_text(r, "<< HOME", x + 12.0f, y + 11.0f, 1.0f,
                      SHELL_TEXT[0], SHELL_TEXT[1], SHELL_TEXT[2], 1.0f);
    if (module_index >= 0 && module_index < w_module_count) {
        zcsr_gl_draw_text(r, w_modules[module_index].title, 140.0f, 14.0f, 1.6f,
                          SHELL_ACCENT[0], SHELL_ACCENT[1], SHELL_ACCENT[2], 1.0f);
    }
}

/* Renders the v2 document-driven settings overlay over the (already queued)
 * page content. The panel goes through the UIM -> Paint chain (UIPageView); the
 * offscreen texture is only reused to composite at the adjustable opacity.
 * 中文：在已入队的 page content 之上渲染 v2 文档驱动设置 overlay。panel 经 UIM -> Paint 链
 * （UIPageView）绘制；离屏纹理仅用于按可调透明度 composite。 */
#if defined(ZCSR_RUNTIME_WITH_SETTINGS_PAGE)
static void render_settings_overlay(zcsr_gl_renderer* r) {
    int px, py, pw, ph;
    float dim, opacity;

    layout_settings_overlay(&px, &py, &pw, &ph);
    dim = (float)(g_biz.dim * 0.01);
    opacity = (float)(g_biz.opacity * 0.01);

    uim_settings_page_v2_set_bounds(&w_v2_page, px, py, pw, ph);
    uim_settings_page_v2_set_dpi_scale(&w_v2_page, runtime_dpi_scale());
    uim_settings_page_v2_update(&w_v2_page);

    if (w_panel_tex == 0 || w_panel_tex_w != pw || w_panel_tex_h != ph) panel_tex_ensure();

    if (w_panel_tex == 0 || opacity >= 0.995f) {
        /* Opaque content (default 100%) draws straight to the window through the
         * Paint chain; the FBO round trip only runs when the panel is faded.
         * 中文：不透明（默认 100%）经 Paint 链直画窗口；仅当 panel 调淡时才走 FBO 往返。 */
        zcsr_gl_flush(r);
        zcsr_gl_fill_rect(r, 0.0f, 0.0f, (float)w_cw, (float)w_ch, 0.0f, 0.0f, 0.0f, dim);
        (void)uim_settings_page_v2_render(&w_v2_page, w_v2_view, r, px, py, pw, ph);
        return;
    }

    zcsr_gl_flush(r);
    zcsr_gl_fill_rect(r, 0.0f, 0.0f, (float)w_cw, (float)w_ch, 0.0f, 0.0f, 0.0f, dim);
    zcsr_gl_flush(r);

    zcsr_gl_set_target(r, w_panel_tex);
    zcsr_gl_fill_rect(r, 0.0f, 0.0f, (float)pw, (float)ph, 0.0f, 0.0f, 0.0f, 1.0f);
    (void)uim_settings_page_v2_render(&w_v2_page, w_v2_view, r, 0, 0, pw, ph);
    zcsr_gl_flush(r);
    zcsr_gl_set_target(r, 0);

    zcsr_gl_queue_atlas_sprite(r, w_panel_tex,
                               (float)px, (float)py, (float)pw, (float)ph,
                               0.0f, 1.0f, 1.0f, 0.0f,
                               1.0f, 1.0f, 1.0f, opacity);
}
#else
/* No page manager: the shell owns no settings page and exposes no SETTINGS
 * entry. Runtime remains fully usable; a developer can supply their own page
 * manager module later without changing shell core.
 * 中文：没有 page manager：shell 不拥有 settings page，也不暴露 SETTINGS 入口。Runtime 仍可完整
 * 使用；开发者之后可提供自己的 page manager module，而不改变 shell core。 */
static void open_settings_overlay(void) {}
static void close_settings(bool apply) { (void)apply; }
static void render_settings_overlay(zcsr_gl_renderer* r) { (void)r; }
static void panel_tex_ensure(void) {}
#endif

/* ================================================================== */
/*  Shell main loop                                                    */
/* ================================================================== */
int zcsr_runtime_shell_run(const zcsr_runtime_shell_module* modules, int module_count,
                     int argc, char** argv) {
    int i;
    int exit_code = 0;
    uint64_t frame_start_ns = zcsr_clock_now_ns();
    const char* shell_title = "zcsr window shell";

    w_autoquit = false;
    if (argv != NULL) {
        int argi;
        for (argi = 1; argi < argc; ++argi) {
            if (argv[argi] != NULL && strcmp(argv[argi], "autoquit") == 0) {
                w_autoquit = true;
                break;
            }
        }
    }
    if (module_count > SHELL_MAX_MODULES) module_count = SHELL_MAX_MODULES;
    w_modules = modules;
    w_module_count = module_count;
    /* Optional host-provided startup resolution. The renderer's offscreen frame
     * is sized from the native window surface at zcsr_gl_create(), so the size has to be in
     * place before that call; a later native window surface resize does not resize the FBO.
     * 中文：可选 host 提供的启动分辨率。renderer 离屏 frame 在 zcsr_gl_create() 时按 native window surface 确定
     * 尺寸，所以尺寸必须在该调用前就位；之后 native window surface resize 不会调整 FBO。 */
    {
        int shell_w = SHELL_W;
        int shell_h = SHELL_H;
        const char* ws = getenv("ZCSR_SHELL_W");
        const char* hs = getenv("ZCSR_SHELL_H");
        if (ws != NULL && hs != NULL) {
            char* endw;
            char* endh;
            long w = strtol(ws, &endw, 10);
            long h = strtol(hs, &endh, 10);
            if (endw != ws && endh != hs && *endw == '\0' && *endh == '\0' &&
                w >= 320 && h >= 240 && w <= 3840 && h <= 2160) {
                shell_w = (int)w;
                shell_h = (int)h;
            }
        }
        w_startup_w = shell_w;
        w_startup_h = shell_h;
    }
    /* A single module is the application itself (editor/player): use its name
     * as the OS title. Multi-module shells keep the neutral test-host title.
     * 中文：单 module 即应用本身（editor/player）：用其名称作为 OS title。多 module shell 保留中性
     * test-host 标题。 */
    if (module_count == 1 && modules && modules[0].title && modules[0].title[0])
        shell_title = modules[0].title;
    w_frame_host.renderer = NULL;
    w_frame_host.cw = w_startup_w;
    w_frame_host.ch = w_startup_h;
    w_tasks = zcsr_task_scheduler_create(4);
    w_frame_loop = zcsr_frame_loop_create((size_t)module_count + 1u);
    if (!w_frame_loop) {
        zcsr_log_write(ZCSR_LOG_LEVEL_ERROR, "shell", "FAIL: frame loop allocation\n");
        zcsr_task_scheduler_destroy(w_tasks);
        w_tasks = NULL;
        return 1;
    }
    for (i = 0; i < module_count; ++i) {
        zcsr_frame_module_desc desc;
        memset(&desc, 0, sizeof(desc));
        desc.title = modules[i].title;
        desc.service = false;
        desc.user = (void*)&w_modules[i];
        desc.init = shell_frame_init;
        desc.tick = shell_frame_tick;
        desc.shutdown = shell_frame_shutdown;
        if (!zcsr_frame_loop_add_module(w_frame_loop, &desc)) {
            zcsr_log_write(ZCSR_LOG_LEVEL_ERROR, "shell", "FAIL: frame module registration\n");
            zcsr_frame_loop_destroy(w_frame_loop);
            w_frame_loop = NULL;
            zcsr_task_scheduler_destroy(w_tasks);
            w_tasks = NULL;
            return 1;
        }
    }
    w_active_module = (module_count == 1) ? 0 : -1;

    zcsr_log_write(ZCSR_LOG_LEVEL_INFO, "shell", "=== %s ===\n", shell_title);
#if defined(ZCSR_RUNTIME_WITH_SETTINGS_PAGE)
    zcsr_log_write(ZCSR_LOG_LEVEL_INFO, "shell", "single-window shell; optional SETTINGS page enabled; %d module(s)\n",
           module_count);
#else
    zcsr_log_write(ZCSR_LOG_LEVEL_INFO, "shell", "single-window shell; no page-manager dependency; %d module(s)\n",
           module_count);
#endif

    w_surface = zcsr_surface_create(shell_title,
                                    (zcsr_rect){ 80, 80, w_startup_w, w_startup_h });
    if (!w_surface) { zcsr_log_write(ZCSR_LOG_LEVEL_ERROR, "shell", "FAIL: no surface\n"); return 1; }

    /* The platform default is a topmost fullscreen overlay (no taskbar, no Alt-Tab,
     * cursor feels lost). Switch to a NORMAL window immediately: taskbar icon,
     * Alt-Tab switchable, never topmost, visible mouse cursor.
     * 中文：platform 默认是置顶全屏 overlay（无任务栏、无 Alt-Tab、光标容易找不到）。立即切换到
     * NORMAL window：任务栏图标、可 Alt-Tab、绝不置顶、鼠标光标可见。 */
    if (!zcsr_surface_set_mode(w_surface, ZCSR_WINDOW_WINDOWED)) {
        zcsr_log_write(ZCSR_LOG_LEVEL_ERROR, "shell", "WARN: windowed mode switch failed\n");
    }
    zcsr_surface_set_client_size(w_surface, w_startup_w, w_startup_h);
    shell_apply_min_client_size();
    {
        int actual_w = 0, actual_h = 0;
        zcsr_surface_get_client_size(w_surface, &actual_w, &actual_h);
        if (actual_w > 0 && actual_h > 0) {
            w_startup_w = w_cw = actual_w;
            w_startup_h = w_ch = actual_h;
            w_frame_host.cw = actual_w;
            w_frame_host.ch = actual_h;
        }
    }
    zcsr_surface_set_focus_callback(w_surface, shell_surface_focus, NULL);

    w_renderer = zcsr_gl_create(w_surface, renderer_buf, sizeof(renderer_buf));
    w_frame_host.renderer = w_renderer;
    /* Default font: a real TTF; the 8x8 font is only the fallback. Resolution
     * order: ZCSR_FONT_TTF -> system UI font (segoeui/arial/DejaVu). A game
     * that wants its own font calls zcsr_gl_font_from_file(its filesystem
     * path); the engine does not change.
     * 中文对照：默认字体是真实 TTF，8x8 只作兜底；解析顺序 ZCSR_FONT_TTF -> 系统 UI 字体
     * （segoeui/arial/DejaVu）。游戏想用自带字体时调用 zcsr_gl_font_from_file(自己的
     * filesystem path)，引擎不用改。 */
    if (w_renderer) {
        /* TTF bytes (~1MB) + zcsr_font copy (~1.1MB) + atlas (4.26MB), 6MB is insufficient. 中文：TTF 字节约 1MB + zcsr_font 副本约 1.1MB + atlas 4.26MB，6MB 不够 */
        static unsigned char w_font_buf[16u * 1024u * 1024u];
        const char* pxs = getenv("ZCSR_FONT_PX");
        float dpi = runtime_dpi_scale();
        int px = (int)(16.0f * dpi + 0.5f);   /* 96-DPI design size, scaled once */
        if (px < 8) px = 8;
        if (pxs && pxs[0]) {
            char* end;
            long v = strtol(pxs, &end, 10);
            if (end && *end == '\0' && v > 0 && v <= 512) px = (int)v;
        }
        if (zcsr_gl_font_default(w_renderer, px, w_font_buf, sizeof(w_font_buf))) {
            zcsr_log_write(ZCSR_LOG_LEVEL_INFO, "shell", "[font] default TTF bound @ %dpx (dpi %.2f)\n",
                           px, dpi);
        } else {
            zcsr_log_write(ZCSR_LOG_LEVEL_INFO, "shell", "[font] no system TTF found, using builtin 8x8\n");
        }
    }
    if (!w_renderer) {
        zcsr_log_write(ZCSR_LOG_LEVEL_ERROR, "shell", "FAIL: no renderer\n");
        zcsr_surface_destroy(w_surface);
        return 1;
    }
    zcsr_gl_set_vsync(w_renderer, true);

    w_input = zcsr_input_init(input_buf, sizeof(input_buf));
    if (!w_input) { zcsr_log_write(ZCSR_LOG_LEVEL_ERROR, "shell", "FAIL: no input\n"); exit_code = 1; goto cleanup; }

    w_inputext = zcsr_input_ext_init(inputext_buf, sizeof(inputext_buf));
    if (!w_inputext) { zcsr_log_write(ZCSR_LOG_LEVEL_ERROR, "shell", "FAIL: no input_ext\n"); exit_code = 1; goto cleanup; }

    zcsr_surface_get_client_size(w_surface, &w_cw, &w_ch);
    if (w_cw <= 0 || w_ch <= 0) { w_cw = w_startup_w; w_ch = w_startup_h; }

#if defined(ZCSR_RUNTIME_WITH_SETTINGS_PAGE)
    {
        uim_SettingsPageCallbacks v2_cb;
        memset(&v2_cb, 0, sizeof(v2_cb));
        v2_cb.on_apply = host_on_apply;
        v2_cb.action_exists = host_action_exists;
        v2_cb.user = NULL;
        /* Per §4.3: supply the DPI scale before init. 中文：先供 DPI 再初始化。 */
        uim_settings_page_v2_set_dpi_scale(&w_v2_page, runtime_dpi_scale());
        if (uim_settings_page_v2_init(&w_v2_page, &v2_cb) != uim_OK) {
            zcsr_log_write(ZCSR_LOG_LEVEL_ERROR, "shell", "FAIL: settings v2 init\n");
            exit_code = 1; goto cleanup;
        }
        w_v2_view = uipage_view_create();
        if (w_v2_view == NULL) {
            zcsr_log_write(ZCSR_LOG_LEVEL_ERROR, "shell", "FAIL: settings v2 view\n");
            exit_code = 1; goto cleanup;
        }
        uipage_view_set_dpi_scale(w_v2_view, runtime_dpi_scale());
        w_mixer = zcsr_mix_start();
        shell_refresh_output_devices();
        g_biz.output = shell_output_baseline_index();
        shell_output_devices_into_page();
        seed_settings_page();
    }
#endif

    /* A single module is the application main interface (editor/player): enter
     * the module directly, skip home, and do not overlay the "<< HOME" chrome,
     * otherwise it covers the editor's own top bar.
     * 中文对照：单 module = 应用主界面（editor/player），直接进入模块，不经过 home，也不叠加
     * "<< HOME" chrome，否则会盖住编辑器自己的顶栏。 */
    if (w_module_count == 1) w_active_module = 0;

#if defined(ZCSR_RUNTIME_WITH_SETTINGS_PAGE)
    zcsr_log_write(ZCSR_LOG_LEVEL_INFO, "shell", "Ready. window %dx%d, settings v2 overlay\n", w_cw, w_ch);
#else
    zcsr_log_write(ZCSR_LOG_LEVEL_INFO, "shell", "Ready. window %dx%d\n", w_cw, w_ch);
#endif
    fflush(stdout);

    while (w_running) {
        zcsr_key_event ev;
        zcsr_mouse_state mst;

        zcsr_input_pump(w_input, w_surface);
        zcsr_input_ext_pump(w_inputext, w_surface);
        zcsr_surface_pump_events(w_surface);
        /* Deliver UTF-8 text produced by WM_CHAR/WM_IME_CHAR (or the platform
         * equivalent) to the active module. Keyboard events carrying text are
         * deliberately excluded from the key callback path above; without this
         * drain an editor's text fields never receive typed characters.
         * 中文：把 WM_CHAR/WM_IME_CHAR（或平台等价物）产生的 UTF-8 文本传给活动 module。携带文本的
         * 键盘事件刻意排除在上面的 key callback 之外；没有这个 drain，editor 文本字段永远收不到输入
         * 字符。 */
        {
            char text[256];
            size_t text_n = zcsr_input_ext_take_text(w_inputext, text,
                                                    sizeof text - 1);
            if (text_n > 0) {
                text[text_n] = '\0';
#if defined(ZCSR_RUNTIME_WITH_SETTINGS_PAGE)
                if (!w_settings_open)
#endif
                if (w_active_module >= 0 && w_active_module < w_module_count
                    && w_modules[w_active_module].text != NULL) {
                    w_modules[w_active_module].text(text,
                                                    w_modules[w_active_module].user);
                }
            }
        }
        if (zcsr_window_close_requested(w_surface)) {
            bool allow = true;
            if (w_active_module >= 0 && w_active_module < w_module_count &&
                w_modules[w_active_module].close_request != NULL) {
                allow = w_modules[w_active_module].close_request(
                    w_modules[w_active_module].user);
            }
            if (allow) w_running = false;
        }

        shell_apply_min_client_size();
        {
            int cw = 0, ch = 0;
            zcsr_surface_get_client_size(w_surface, &cw, &ch);
            if (cw > 0 && ch > 0 && (cw != w_cw || ch != w_ch)) {
                w_cw = cw;
                w_ch = ch;
                if (w_settings_open) panel_tex_ensure(); /* re-layout the overlay */
            }
        }

        mst = zcsr_input_ext_mouse(w_inputext);
        g_runtime_shell_mouse_x = mst.x;
        g_runtime_shell_mouse_y = mst.y;
        g_runtime_shell_wheel = mst.wheel;
        {
            unsigned int pressed = (unsigned int)((mst.buttons & ~w_prev_mouse_buttons) |
                                                  mst.pressed);
            unsigned int released = (unsigned int)((~mst.buttons & w_prev_mouse_buttons) |
                                                   mst.released);
            if (w_active_module >= 0 && !w_settings_open &&
                w_modules[w_active_module].pointer != NULL) {
                /* Absolute window coordinates only. No relative mouse dx/dy
                 * exists in this path; dpi_multiplier is not applied here. */
                w_modules[w_active_module].pointer(mst.x, mst.y, mst.buttons,
                                                  pressed, released,
                                                  w_modules[w_active_module].user);
            }
        }

        /* ---- mouse routing ---- */
#if defined(ZCSR_RUNTIME_WITH_SETTINGS_PAGE)
        if (w_settings_open) {
            /* The v2 page hit-tests against document-authoritative window
             * coordinates, so the cursor position is fed through unchanged.
             * 中文：v2 页按文档权威的窗口坐标命中；光标位置原样喂入，不再二次平移。 */
            unsigned int pressed = (unsigned int)((mst.buttons & ~w_prev_mouse_buttons) |
                                                  mst.pressed);
            unsigned int released = (unsigned int)((~mst.buttons & w_prev_mouse_buttons) |
                                                   mst.released);
            uim_SettingsPointerAction pact;
            if (pressed & ZCSR_MOUSE_LEFT) pact = UIM_SETTINGS_POINTER_DOWN;
            else if (released & ZCSR_MOUSE_LEFT) pact = UIM_SETTINGS_POINTER_UP;
            else pact = UIM_SETTINGS_POINTER_MOVE;
            (void)uim_settings_page_v2_pointer(&w_v2_page, (float)mst.x, (float)mst.y,
                                               pact, (mst.buttons & ZCSR_MOUSE_LEFT) ? 1 : 0);
        } else
#endif
        {
            bool clicked = (mst.buttons & ZCSR_MOUSE_LEFT) != 0 &&
                           (w_prev_mouse_buttons & ZCSR_MOUSE_LEFT) == 0;
            if (clicked) {
                if (w_active_module < 0) {
                    int total = home_button_count();
                    for (i = 0; i < total; ++i) {
                        float x, y, bw, bh;
                        home_button_rect(i, &x, &y, &bw, &bh);
                        if (point_in_rect(mst.x, mst.y, x, y, bw, bh)) {
                            if (i < w_module_count) {
                                w_active_module = i;
                                zcsr_log_write(ZCSR_LOG_LEVEL_INFO, "shell", "[shell] enter module: %s\n", w_modules[i].title);
                            }
#if defined(ZCSR_RUNTIME_WITH_SETTINGS_PAGE)
                            else if (i == w_module_count) {
                                open_settings_overlay();
                            }
#endif
                            else {
                                w_running = false;
                            }
                            break;
                        }
                    }
                } else {
                    float x, y, bw, bh;
                    home_back_rect(&x, &y, &bw, &bh);
                    if (w_module_count > 1 && point_in_rect(mst.x, mst.y, x, y, bw, bh)) {
                        zcsr_log_write(ZCSR_LOG_LEVEL_INFO, "shell", "[shell] back to home\n");
                        w_active_module = -1;
                    }
                }
            }
        }
        w_prev_mouse_buttons = mst.buttons;

        /* ---- keyboard routing ---- */
        while (zcsr_input_poll(w_input, &ev)) {
            if (ev.action != ZCSR_KEY_DOWN || ev.text) continue;
#if defined(ZCSR_RUNTIME_WITH_SETTINGS_PAGE)
            if (w_settings_open) {
                if (!ev.repeat && ev.key == ZCSR_KEY_R) { reset_settings_page(); continue; }
                if (!ev.repeat) {
                    int result = uim_settings_page_v2_handle_key(&w_v2_page, map_settings_key(ev.key));
                    if (result == 1) close_settings(true);
                    else if (result == -1) close_settings(false);
                }
                continue;
            }
#endif
            if (w_active_module < 0) {
                if (!ev.repeat && ev.key == ZCSR_KEY_ESCAPE) { w_running = false; continue; }
#if defined(ZCSR_RUNTIME_WITH_SETTINGS_PAGE)
                if (!ev.repeat && ev.key == ZCSR_KEY_S) { open_settings_overlay(); continue; }
#endif
            } else {
                bool consumed = false;
                /* The module consumes the key first: editor uses S to switch
                 * its own settings page and must not have it preempted by the
                 * shell; when the module does not consume it, the shell treats
                 * S as the global settings entry.
                 * 中文对照：模块优先消费按键；editor 用 S 切自己的设置页，不能被 shell 抢先
                 * 吃掉；模块不消费时，shell 才把 S 当成全局设置入口。 */
                if (w_modules[w_active_module].key_ex != NULL) {
                    consumed = w_modules[w_active_module].key_ex(
                        (int)ev.key, ev.repeat, w_modules[w_active_module].user);
                } else if (w_modules[w_active_module].key != NULL) {
                    consumed = w_modules[w_active_module].key((int)ev.key,
                                                             w_modules[w_active_module].user);
                }
#if defined(ZCSR_RUNTIME_WITH_SETTINGS_PAGE)
                if (!consumed && !ev.repeat && ev.key == ZCSR_KEY_S) {
                    open_settings_overlay();
                    continue;
                }
#endif
                if (!consumed && !ev.repeat && ev.key == ZCSR_KEY_ESCAPE) {
                    zcsr_log_write(ZCSR_LOG_LEVEL_INFO, "shell", "[shell] back to home\n");
                    w_active_module = -1;
                }
            }
        }

        /* ---- autoquit self-test script ---- */
        if (w_autoquit && w_frame == 20 && w_module_count > 0) {
            w_active_module = 0;
            zcsr_log_write(ZCSR_LOG_LEVEL_INFO, "shell", "autoquit: enter module 0\n");
        }
        if (w_autoquit && w_frame == 40 && w_module_count > 0) {
            if (w_modules[0].key != NULL) {
                (void)w_modules[0].key(ZCSR_KEY_SPACE, w_modules[0].user);
                zcsr_log_write(ZCSR_LOG_LEVEL_INFO, "shell", "autoquit: sent SPACE to module\n");
            }
        }
        if (w_autoquit && w_frame == 50 && w_module_count > 0 &&
            w_modules[0].pointer != NULL) {
            w_modules[0].pointer(300, 110, ZCSR_MOUSE_LEFT, ZCSR_MOUSE_LEFT, 0,
                                 w_modules[0].user);
            zcsr_log_write(ZCSR_LOG_LEVEL_INFO, "shell", "autoquit: sent pointer down\n");
        }
        if (w_autoquit && w_frame == 55 && w_module_count > 0 &&
            w_modules[0].pointer != NULL) {
            w_modules[0].pointer(300, 110, 0, 0, ZCSR_MOUSE_LEFT,
                                 w_modules[0].user);
        }
#if defined(ZCSR_RUNTIME_WITH_SETTINGS_PAGE)
        if (w_autoquit && w_frame == 60) open_settings_overlay();
        if (w_autoquit && w_frame == 90) close_settings(false);
#endif
        if (w_autoquit && w_frame >= 150) w_running = false;

        /* ---- render ---- */
        zcsr_gl_begin(w_renderer);
        zcsr_gl_clear(w_renderer, SHELL_BG[0], SHELL_BG[1], SHELL_BG[2], 1.0f);

        w_frame_host.cw = w_cw;
        w_frame_host.ch = w_ch;
        (void)zcsr_frame_loop_set_active(w_frame_loop, w_active_module);
        if (w_active_module < 0) {
            render_home(w_renderer, mst.x, mst.y);
        } else {
            /* Module lifecycle/frame is owned by zcsr_frame_loop, not by shell
             * branches. The host context is only the current renderer/client size.
             * 中文：module lifecycle/frame 归 zcsr_frame_loop，不归 shell 分支。host context 只是当前
             * renderer/client size。 */
            {
                uint64_t now_ns = zcsr_clock_now_ns();
                double dt = (double)(now_ns - frame_start_ns) / 1000000000.0;
                if (dt <= 0.0) dt = 1.0 / 60.0;
                if (!zcsr_frame_loop_tick(w_frame_loop, &w_frame_host, dt)) {
                    zcsr_log_write(ZCSR_LOG_LEVEL_ERROR, "shell", "FAIL: module frame\n");
                    w_running = false;
                    break;
                }
            }
            if (w_module_count > 1) {
                render_module_chrome(w_renderer, mst.x, mst.y, w_active_module);
            }
        }

#if defined(ZCSR_RUNTIME_WITH_SETTINGS_PAGE)
        if (w_settings_open) {
            render_settings_overlay(w_renderer);
        }
#endif

        zcsr_gl_flush(w_renderer);
        zcsr_gl_present(w_renderer);

        /* Pacing is left to vsync; there is no hidden fixed-rate sleep.
         * 中文：节奏交给 vsync，不使用隐藏的固定速率 sleep。 */
        frame_start_ns = zcsr_clock_now_ns();
        ++w_frame;
    }

cleanup:
    if (w_frame_loop) {
        zcsr_frame_loop_shutdown(w_frame_loop, &w_frame_host);
        zcsr_frame_loop_destroy(w_frame_loop);
        w_frame_loop = NULL;
    }
    /* Close every Host-owned document-bound session after the module shutdown
     * callbacks and before the renderer/surface teardown. Idempotent.
     * 中文：模块关闭回调之后、渲染器/窗口销毁之前，关闭全部 Host 持有的文档绑定 session；幂等。 */
    zcsr_runtime_shell_shutdown_all_sessions();
    zcsr_task_scheduler_destroy(w_tasks);
    w_tasks = NULL;
#if defined(ZCSR_RUNTIME_WITH_SETTINGS_PAGE)
    if (w_panel_tex != 0) { zcsr_gl_texture_destroy(w_renderer, w_panel_tex); w_panel_tex = 0; }
    if (w_v2_view) { uipage_view_destroy(w_v2_view); w_v2_view = NULL; }
    uim_settings_page_v2_destroy(&w_v2_page);
    if (w_mixer) { zcsr_mix_stop(w_mixer); w_mixer = NULL; }
#endif
    if (w_inputext) zcsr_input_ext_shutdown(w_inputext);
    if (w_renderer) zcsr_gl_destroy(w_renderer);
    if (w_surface) zcsr_surface_destroy(w_surface);
    zcsr_log_write(ZCSR_LOG_LEVEL_INFO, "shell", "=== window shell ended (%d frames) ===\n", w_frame);
    return exit_code;
}

int zcsr_window_game_run(const zcsr_runtime_shell_module* modules, int module_count,
                         int argc, char** argv) {
    return zcsr_runtime_shell_run(modules, module_count, argc, argv);
}

