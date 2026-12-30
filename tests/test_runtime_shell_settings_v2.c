/* v2 document-driven settings overlay shell routing test.
 *
 * A synthetic key is queued into the shell's one zcsr_input ring through
 * zcsr_runtime_shell_inject_key(); it is consumed by the normal
 * zcsr_input_poll()/keyboard-routing branch in zcsr_window_game_run(). This
 * covers the shell's S open/close, v2 tab cycling, row stepping, dirty state,
 * reset, cancel and the Apply dispatch to the real engine APIs, not just the
 * v2 page handler in isolation.
 * 中文对照：v2 文档驱动设置 overlay 的 shell 路由测试。合成按键经
 * zcsr_runtime_shell_inject_key() 排入 shell 的单一 zcsr_input 环，再由
 * zcsr_window_game_run() 常规轮询/键盘分支消费。覆盖 shell 的 S 开合、v2 标签切换、行步进、
 * dirty 态、Reset、Cancel 以及到真实 engine API 的 Apply 分派，而不孤立测试 v2 页处理器。
 */
#include "zcsr_runtime_shell.h"
#include "zcsr/input.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int frame_count;
static int failures;
static int init_count;
static int shutdown_count;
static int module_key_count;
static int apply_count_before;
static int apply_count_after;
static float dpi_scale_before;

#define CHECK(cond, msg)                                                     \
    do {                                                                     \
        if (!(cond)) {                                                       \
            printf("FAIL: %s (frame %d)\n", (msg), frame_count);             \
            ++failures;                                                      \
        }                                                                    \
    } while (0)

static bool dummy_init(zcsr_gl_renderer* r, int cw, int ch, void* user) {
    (void)r; (void)cw; (void)ch; (void)user;
    ++init_count;
    return true;
}

static void dummy_shutdown(zcsr_gl_renderer* r, void* user) {
    (void)r; (void)user;
    ++shutdown_count;
}

static void inject(zcsr_keycode key, zcsr_key_action action) {
    CHECK(zcsr_runtime_shell_inject_key(key, action), "shell key injection");
}

static bool dummy_key(int key, void* user) {
    (void)user;
    ++module_key_count;
    /* The module consumes only SPACE; S/R/Tab/arrows/Esc fall through to the
     * shell settings overlay. 中文：module 只消费 SPACE；S/R/Tab/箭头/Esc 透传给
     * shell settings overlay。 */
    return key == ZCSR_KEY_SPACE;
}

static void dummy_frame(zcsr_gl_renderer* r, int cw, int ch, void* user) {
    (void)r; (void)cw; (void)ch; (void)user;

    switch (frame_count) {
    case 3:  inject(ZCSR_KEY_S, ZCSR_KEY_DOWN); break;
    case 4:  inject(ZCSR_KEY_S, ZCSR_KEY_UP); break;
    case 5:
        CHECK(zcsr_runtime_shell_test_settings_open(), "S opens v2 overlay");
        CHECK(zcsr_runtime_shell_test_settings_tab() == 0, "v2 starts on Video tab");
        CHECK(!zcsr_runtime_shell_test_settings_dirty(), "v2 starts clean");
        dpi_scale_before = zcsr_runtime_shell_dpi_scale();
        apply_count_before = zcsr_runtime_shell_test_settings_apply_count();
        break;
    case 6:  inject(ZCSR_KEY_TAB, ZCSR_KEY_DOWN); break;
    case 7:  inject(ZCSR_KEY_TAB, ZCSR_KEY_UP); break;
    case 8:  CHECK(zcsr_runtime_shell_test_settings_tab() == 1, "Tab cycles to Graphics"); break;
    case 9:  inject(ZCSR_KEY_ARROW_RIGHT, ZCSR_KEY_DOWN); break;
    case 10: inject(ZCSR_KEY_ARROW_RIGHT, ZCSR_KEY_UP); break;
    case 11: CHECK(zcsr_runtime_shell_test_settings_dirty(), "step marks v2 dirty"); break;
    case 12: inject(ZCSR_KEY_R, ZCSR_KEY_DOWN); break;
    case 13: inject(ZCSR_KEY_R, ZCSR_KEY_UP); break;
    /* v2 reset restores defaults as a pending change; it keeps the overlay open
     * and leaves the page dirty until Apply/Cancel settles it.
     * 中文：v2 reset 把默认值作为暂存项恢复；overlay 保持打开，在 Apply/Cancel 结算前保持 dirty。 */
    case 14: CHECK(zcsr_runtime_shell_test_settings_open(), "R keeps v2 overlay open"); break;
    case 15: inject(ZCSR_KEY_ARROW_RIGHT, ZCSR_KEY_DOWN); break;
    case 16: inject(ZCSR_KEY_ARROW_RIGHT, ZCSR_KEY_UP); break;
    case 17: CHECK(zcsr_runtime_shell_test_settings_dirty(), "step again marks dirty"); break;
    case 18:
        /* Drive the Apply stage through the shell-owned v2 page; the real
         * on_apply dispatch to engine APIs runs on this path.
         * 中文：经 shell 拥有的 v2 页驱动 Apply；真实 on_apply 分派在这条路径上执行。 */
        zcsr_runtime_shell_test_settings_apply();
        apply_count_after = zcsr_runtime_shell_test_settings_apply_count();
        CHECK(apply_count_after > apply_count_before, "Apply dispatched to engine APIs");
        CHECK(zcsr_runtime_shell_test_settings_dpi_multiplier() > 0.0, "dpi multiplier recorded");
        CHECK(fabsf(zcsr_runtime_shell_dpi_scale() - dpi_scale_before) < 1e-6f,
              "settings apply does not scale UI DPI");
        zcsr_runtime_shell_test_settings_set_dpi_multiplier(3.5);
        CHECK(fabs(zcsr_runtime_shell_test_settings_dpi_multiplier() - 3.5) < 1e-6,
              "dpi multiplier seam records 3.5");
        CHECK(fabsf(zcsr_runtime_shell_dpi_scale() - dpi_scale_before) < 1e-6f,
              "dpi_multiplier never changes UI DPI");
        zcsr_runtime_shell_test_settings_set_dpi_multiplier(0.05);
        CHECK(fabs(zcsr_runtime_shell_test_settings_dpi_multiplier() - 0.05) < 1e-6,
              "dpi multiplier seam records 0.05");
        CHECK(fabsf(zcsr_runtime_shell_dpi_scale() - dpi_scale_before) < 1e-6f,
              "0.05 sensitivity does not change UI DPI");
        zcsr_runtime_shell_test_settings_set_dpi_multiplier(20.0);
        CHECK(fabs(zcsr_runtime_shell_test_settings_dpi_multiplier() - 20.0) < 1e-6,
              "dpi multiplier seam records 20.0");
        CHECK(fabsf(zcsr_runtime_shell_dpi_scale() - dpi_scale_before) < 1e-6f,
              "20.0 sensitivity does not change UI DPI");
        CHECK(zcsr_runtime_shell_test_settings_master_gain() >= 0.0, "master gain recorded");
        /* Output-device mapping: index 0 is the system default (empty endpoint);
         * the committed index stays within the enumerated range; an out-of-range
         * index is rejected without touching the backend. Headless backends with
         * no enumeration support report 0 real devices, leaving only Default.
         * 中文：输出设备映射：0=默认(空端点)；已提交索引在枚举范围内；越界被拒。无头无枚举后端
         * 报 0 个真实设备，仅默认项。 */
        {
            int oc = zcsr_runtime_shell_test_settings_output_device_count();
            int oi = zcsr_runtime_shell_test_settings_output_device_index();
            char ep[128] = { 0 };
            CHECK(oc >= 0, "output device count enumerated");
            CHECK(oi >= 0 && oi <= oc, "committed output index in range");
            CHECK(zcsr_runtime_shell_test_settings_output_device_endpoint(0, ep, sizeof(ep)),
                  "index 0 endpoint query ok");
            CHECK(ep[0] == '\0', "index 0 maps to system default (empty endpoint)");
            CHECK(!zcsr_runtime_shell_test_settings_output_device_endpoint(oc + 5, ep, sizeof(ep)),
                  "out-of-range output index rejected");
        }
        /* 32-endpoint boundary: Default + 32 endpoints = 33 options, all mapped.
         * 中文：32 端点边界：默认+32=33 选项全部映射，index 32 -> endpoint[31]，越界拒绝。 */
        {
            enum { BOUND = 32 };
            static const char *ids[BOUND];
            static const char *names[BOUND];
            char ep[128] = { 0 };
            int k;
            for (k = 0; k < BOUND; ++k) {
                char id[32];
                snprintf(id, sizeof(id), "ep%d", k);
                ids[k] = strdup(id);
                names[k] = strdup(id);
            }
            zcsr_runtime_shell_test_settings_output_device_inject(ids, names, BOUND);
            CHECK(zcsr_runtime_shell_test_settings_output_device_count() == BOUND,
                  "32 endpoints injected");
            CHECK(zcsr_runtime_shell_test_settings_output_device_option_rc() == 0,
                  "33 options push returned OK");
            CHECK(zcsr_runtime_shell_test_settings_output_device_endpoint(BOUND, ep, sizeof(ep)),
                  "index 32 endpoint query ok");
            CHECK(strcmp(ep, "ep31") == 0, "index 32 maps to endpoint[31]");
            CHECK(zcsr_runtime_shell_test_settings_output_device_endpoint(0, ep, sizeof(ep)),
                  "index 0 still system default");
            CHECK(ep[0] == '\0', "default endpoint empty after inject");
            CHECK(!zcsr_runtime_shell_test_settings_output_device_endpoint(BOUND + 1, ep, sizeof(ep)),
                  "index 33 out of range rejected");
            for (k = 0; k < BOUND; ++k) { free((void *)ids[k]); free((void *)names[k]); }
        }
        break;
    case 19: inject(ZCSR_KEY_ESCAPE, ZCSR_KEY_DOWN); break;
    case 20: inject(ZCSR_KEY_ESCAPE, ZCSR_KEY_UP); break;
    case 21:
        CHECK(!zcsr_runtime_shell_test_settings_open(), "Esc cancels and closes v2 overlay");
        CHECK(!zcsr_runtime_shell_test_settings_dirty(), "cancel reverts pending v2 edits");
        break;
    case 22: inject(ZCSR_KEY_S, ZCSR_KEY_DOWN); break;
    case 23: inject(ZCSR_KEY_S, ZCSR_KEY_UP); break;
    case 24: CHECK(zcsr_runtime_shell_test_settings_open(), "S reopens v2 overlay"); break;
    default: break;
    }
    ++frame_count;
}

int main(void) {
    zcsr_runtime_shell_module mod;
    char* argv[] = { (char*)"zcsr_runtime_shell_settings_v2", (char*)"autoquit", NULL };
    int rc;

    memset(&mod, 0, sizeof(mod));
    mod.title = "settings-v2";
    mod.init = dummy_init;
    mod.shutdown = dummy_shutdown;
    mod.frame = dummy_frame;
    mod.key = dummy_key;

    rc = zcsr_window_game_run(&mod, 1, 2, argv);
    CHECK(rc == 0, "shell exit code");
    CHECK(init_count == 1, "module init once");
    CHECK(shutdown_count == 1, "module shutdown once");
    CHECK(frame_count >= 150, "real shell ran to autoquit");
    CHECK(apply_count_after > apply_count_before, "Apply stage wired to real callbacks");
    CHECK(failures == 0, "no v2 overlay routing failures");

    if (failures) {
        printf("runtime_shell_settings_v2: %d failure(s)\n", failures);
        return 1;
    }
    printf("runtime_shell_settings_v2: PASS frames=%d routes=%d apply=%d\n",
           frame_count, module_key_count, apply_count_after);
    return 0;
}
