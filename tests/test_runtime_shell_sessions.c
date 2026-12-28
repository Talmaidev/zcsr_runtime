/* Headless Host session registry test: no window / GL surface.
 *
 * Exercises the shell-owned document-bound RuntimeSession registry: reuse of an
 * existing session, run-mode switching, close, reopened-session identity, and
 * idempotent shutdown_all, plus NULL/empty argument safety. The test never
 * creates a ComponentManager of its own: a NULL borrowed manager lets the
 * session create and own its own manager.
 * 中文：无头 Host session 注册表测试：不开窗口/GL 表面。
 * 覆盖 shell 持有的文档绑定 RuntimeSession 注册表：已有 session 复用、运行模式切换、关闭、
 * 重开身份与 shutdown_all 幂等，以及 NULL/空串参数安全。测试不自建 ComponentManager：
 * 借用 manager 传 NULL，由 session 自建并自有。 */
#include "zcsr_runtime_shell.h"
#include "uim_runtime_session.h"

#include <stdio.h>

#define CHECK(cond, msg)                                                     \
    do {                                                                     \
        if (!(cond)) {                                                       \
            printf("FAIL: %s\n", (msg));                                     \
            ++failures;                                                      \
        }                                                                    \
    } while (0)

static int failures = 0;

int main(void) {
    struct UIM_RuntimeSession *s1 = NULL;
    struct UIM_RuntimeSession *s2 = NULL;
    struct UIM_RuntimeSession *s3 = NULL;
    uint64_t id1 = 0u;
    uint64_t id2 = 0u;

    /* NULL / empty argument safety. 中文：NULL/空串参数安全。 */
    CHECK(zcsr_runtime_shell_session_open(NULL, NULL, 0u, NULL) == NULL, "open(NULL) -> NULL");
    CHECK(zcsr_runtime_shell_session_open("", NULL, 0u, NULL) == NULL, "open(\"\") -> NULL");
    CHECK(zcsr_runtime_shell_session_get(NULL) == NULL, "get(NULL) -> NULL");
    CHECK(zcsr_runtime_shell_session_get("") == NULL, "get(\"\") -> NULL");
    CHECK(zcsr_runtime_shell_session_close(NULL) == false, "close(NULL) -> false");
    CHECK(zcsr_runtime_shell_session_close("") == false, "close(\"\") -> false");
    CHECK(zcsr_runtime_shell_session_close("no-such-doc") == false,
          "close(unknown) -> false");

    s1 = zcsr_runtime_shell_session_open("doc-a", NULL, 7u, NULL);
    CHECK(s1 != NULL, "open doc-a");
    CHECK(zcsr_runtime_shell_session_get("doc-a") == s1, "get doc-a reuses pointer");
    /* Re-opening the same id returns the same session; no second session.
     * 中文：重复 open 同 id 返回同一 session，不创建第二份。 */
    CHECK(zcsr_runtime_shell_session_open("doc-a", NULL, 7u, NULL) == s1,
          "reopen same id returns the same session");

    id1 = uim_runtime_session_id((UIM_RuntimeSession *)s1);
    CHECK(id1 != 0u, "session id assigned");

    CHECK(uim_runtime_session_set_run_mode((UIM_RuntimeSession *)s1,
                                            uim_RUN_MODE_PLAYING) == uim_OK,
          "set Playing");
    CHECK(uim_runtime_session_run_mode((UIM_RuntimeSession *)s1) == uim_RUN_MODE_PLAYING,
          "run_mode Playing");
    CHECK(uim_runtime_session_set_run_mode((UIM_RuntimeSession *)s1,
                                            uim_RUN_MODE_PAUSED) == uim_OK,
          "set Paused");
    CHECK(uim_runtime_session_run_mode((UIM_RuntimeSession *)s1) == uim_RUN_MODE_PAUSED,
          "run_mode Paused");
    CHECK(uim_runtime_session_set_run_mode((UIM_RuntimeSession *)s1,
                                            uim_RUN_MODE_EDITING) == uim_OK,
          "set Editing");
    CHECK(uim_runtime_session_run_mode((UIM_RuntimeSession *)s1) == uim_RUN_MODE_EDITING,
          "run_mode Editing");
    CHECK(uim_runtime_session_layout_revision((UIM_RuntimeSession *)s1) == 7u,
          "initial layout revision kept");

    /* Second document: an isolated session. 中文：第二份文档：独立 session。 */
    s2 = zcsr_runtime_shell_session_open("doc-b", NULL, 0u, NULL);
    CHECK(s2 != NULL && s2 != s1, "doc-b is a separate session");
    id2 = uim_runtime_session_id((UIM_RuntimeSession *)s2);
    CHECK(id2 != id1, "session ids differ");

    /* Close doc-a: registry lookup must return NULL afterwards.
     * 中文：关闭 doc-a 后注册表查找返回 NULL。 */
    CHECK(zcsr_runtime_shell_session_close("doc-a") == true, "close doc-a");
    CHECK(zcsr_runtime_shell_session_get("doc-a") == NULL,
          "get doc-a NULL after close");
    CHECK(zcsr_runtime_shell_session_close("doc-a") == false,
          "close again -> false");

    /* Reopen a fresh session for doc-a: it must not reuse the destroyed one.
     * 中文：重开 doc-a 得到新 session，不复用已销毁实例。 */
    s3 = zcsr_runtime_shell_session_open("doc-a", NULL, 0u, NULL);
    CHECK(s3 != NULL && s3 != s1, "reopen doc-a is a new session");
    CHECK(uim_runtime_session_id((UIM_RuntimeSession *)s3) != id1,
          "reopen session id differs");

    /* shutdown_all is idempotent. 中文：shutdown_all 幂等。 */
    zcsr_runtime_shell_shutdown_all_sessions();
    CHECK(zcsr_runtime_shell_session_get("doc-a") == NULL,
          "doc-a gone after shutdown_all");
    CHECK(zcsr_runtime_shell_session_get("doc-b") == NULL,
          "doc-b gone after shutdown_all");
    zcsr_runtime_shell_shutdown_all_sessions(); /* second call must be a no-op. 中文：再次调用不做任何事。 */

    if (failures == 0) {
        printf("runtime_shell_sessions: PASS registry sessions tracked\n");
        return 0;
    }
    printf("runtime_shell_sessions: %d failure(s)\n", failures);
    return 1;
}
