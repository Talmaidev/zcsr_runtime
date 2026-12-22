#ifndef ZCSR_TASK_SCHEDULER_H
#define ZCSR_TASK_SCHEDULER_H
/* Runtime-owned general thread pool. It has no rendering, UI or file knowledge;
 * modules submit plain function pointers. Runtime shell creates one instance and
 * exposes it through zcsr_runtime_shell_tasks().
 * 中文对照：Runtime 拥有的通用线程池。它不了解 rendering、UI 或 file；module 只提交普通
 * function pointer。Runtime shell 创建一个实例，并通过 zcsr_runtime_shell_tasks() 暴露。 */
#include <stdbool.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct zcsr_task_scheduler zcsr_task_scheduler;
typedef void (*zcsr_task_fn)(void* user);
typedef void (*zcsr_parallel_fn)(void* user, int index);

/* worker_count <= 0 lets the implementation choose a conservative default.
 * Returns NULL only on allocation/thread-creation failure.
 * 中文：worker_count <= 0 时由实现选择保守默认值；仅在分配或线程创建失败时返回 NULL。 */
zcsr_task_scheduler* zcsr_task_scheduler_create(int worker_count);
/* Stops workers, joins them, and frees the queue. Safe on NULL. 中文：停止 worker、汇合线程并释放队列；NULL 时安全。 */
void zcsr_task_scheduler_destroy(zcsr_task_scheduler* scheduler);

size_t zcsr_task_scheduler_worker_count(const zcsr_task_scheduler* scheduler);

/* Non-blocking enqueue. Returns false when the queue is full. 中文：非阻塞入队；队列满时返回 false。 */
bool zcsr_task_scheduler_submit(zcsr_task_scheduler* scheduler,
                                zcsr_task_fn fn, void* user);

/* Block until every submitted task has completed. Do not call from a worker. 中文：阻塞到所有已提交 task 完成；不要从 worker 内调用。 */
void zcsr_task_scheduler_wait(zcsr_task_scheduler* scheduler);

/* Split [begin,end) into grain-sized chunks and run them on the pool. Blocks.
 * If scheduling fails, the remaining chunk runs inline so work is never lost.
 * 中文：把 [begin,end) 按 grain 大小分块并在线程池上运行；调用会阻塞。若调度失败，剩余块
 * 内联运行，避免工作丢失。 */
void zcsr_task_scheduler_parallel_for(zcsr_task_scheduler* scheduler,
                                      int begin, int end, int grain,
                                      zcsr_parallel_fn fn, void* user);

#ifdef __cplusplus
}
#endif
#endif
