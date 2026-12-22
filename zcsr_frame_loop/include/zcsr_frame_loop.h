#ifndef ZCSR_FRAME_LOOP_H
#define ZCSR_FRAME_LOOP_H
/* Runtime frame/lifecycle owner.
 *
 * zcsr_frame_loop owns frame iteration, optional fixed-step accumulation,
 * service ordering and module init/tick/shutdown. It does not create a window,
 * renderer, input backend or UI document. The host (runtime_shell) supplies a
 * generic host pointer to each callback; product-specific context stays there.
 * 中文对照：Runtime 的 frame/lifecycle 所有者。zcsr_frame_loop 拥有帧迭代、可选固定步长
 * 累积、服务排序和 module init/tick/shutdown；不创建 window、renderer、input backend 或 UI
 * document。host（runtime_shell）给每个回调提供通用 host pointer，产品上下文保存在那里。
 */
#include <stdbool.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct zcsr_frame_loop zcsr_frame_loop;

typedef bool (*zcsr_frame_init_fn)(void* host, void* user);
typedef bool (*zcsr_frame_tick_fn)(void* host, double dt, void* user);
typedef void (*zcsr_frame_shutdown_fn)(void* host, void* user);

typedef struct zcsr_frame_module_desc {
    const char* title;
    /* Services tick whenever the loop runs. A non-service module participates
     * only while it is the active module (one render/gameplay module at a time).
     * 中文：service 在循环每次运行时 tick；非 service module 仅在活动期间参与，同时只有一个
     * render/gameplay module。 */
    bool service;
    void* user;
    zcsr_frame_init_fn init;
    zcsr_frame_tick_fn tick;
    zcsr_frame_shutdown_fn shutdown;
} zcsr_frame_module_desc;

zcsr_frame_loop* zcsr_frame_loop_create(size_t capacity);
/* Calls shutdown for initialized modules with the host recorded by the last
 * tick or shutdown call, then frees the loop. The host pointer must stay valid
 * until destroy returns.
 * 中文：用最后一次 tick 或 shutdown 调用记录的 host，对已初始化 module 调用 shutdown，然后
 * 释放 loop。host pointer 在 destroy 返回前必须保持有效。 */
void zcsr_frame_loop_destroy(zcsr_frame_loop* loop);

bool zcsr_frame_loop_add_module(zcsr_frame_loop* loop,
                                const zcsr_frame_module_desc* desc);
size_t zcsr_frame_loop_module_count(const zcsr_frame_loop* loop);

/* -1 = no active non-service module (shell home screen). 中文：-1 表示没有活动的非 service module（shell home screen）。 */
bool zcsr_frame_loop_set_active(zcsr_frame_loop* loop, int index);
int zcsr_frame_loop_active(const zcsr_frame_loop* loop);

/* 0 disables fixed-step (dt is passed through). A positive value accumulates
 * elapsed seconds and runs at most 8 substeps per call to avoid spiral-of-death.
 * 中文：0 关闭固定步长（dt 直接透传）；正值累积经过秒数，每次调用最多运行 8 个子步，避免
 * spiral-of-death。 */
void zcsr_frame_loop_set_fixed_step(zcsr_frame_loop* loop, double seconds);
double zcsr_frame_loop_fixed_step(const zcsr_frame_loop* loop);

/* Runs service modules, then the active module. Lazy-initializes them once.
 * Returns false if any init/tick callback fails; the caller should stop.
 * 中文：先运行 service module，再运行活动 module；它们只惰性初始化一次。任一 init/tick 回调
 * 失败时返回 false，调用方应停止。 */
bool zcsr_frame_loop_tick(zcsr_frame_loop* loop, void* host, double elapsed_seconds);

/* Shutdown all initialized modules (idempotent). 中文：关闭所有已初始化 module（幂等）。 */
void zcsr_frame_loop_shutdown(zcsr_frame_loop* loop, void* host);

unsigned long long zcsr_frame_loop_frame_index(const zcsr_frame_loop* loop);

#ifdef __cplusplus
}
#endif
#endif
