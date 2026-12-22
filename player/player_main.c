/* player_main.c — standalone package player entry.
 *
 * The player CMake target deliberately does not compile editor_app.cpp, Dear ImGui,
 * EditorKernel, or the editor page manager. The player is an independently
 * runnable runtime component: an editor workspace may invoke it or launch it
 * on demand from an editor build tree, but the player does not depend on the
 * editor and exists and runs standalone. With no argument it opens
 * project.uireproj, resolved relative to the process working directory.
 * 中文对照：player_main.c 是独立 package player 入口。player CMake target 刻意不编译 editor_app.cpp、
 * Dear ImGui、EditorKernel 或 editor page manager。player 是可独立运行的 runtime component：editor
 * workspace 可调用它，或从 editor build tree 按需启动，但 player 不依赖 editor，可独立存在和运行。
 * 无参数时打开 project.uireproj，相对进程 working directory 解析。
 */
#include <stdio.h>
#include <string.h>

#if defined(_WIN32)
#  include <windows.h>
#endif

extern int zcsr_player_main(int argc, char **argv);

#if defined(_WIN32)
/* Hide only the console this process owns; inherited terminals stay visible. 中文：只隐藏本进程独占的 console；继承来的终端保持可见。 */
static void player_hide_own_console(void) {
    DWORD owners[8];
    DWORD count;
    HWND console;
    if (GetConsoleWindow() == NULL) return;
    count = GetConsoleProcessList(owners, (DWORD)(sizeof(owners) / sizeof(owners[0])));
    if (count != 1u) return;
    console = GetConsoleWindow();
    if (console != NULL) ShowWindow(console, SW_HIDE);
}
#endif

int main(int argc, char **argv) {
#if defined(_WIN32)
    player_hide_own_console();
#endif
    if (argc > 1) return zcsr_player_main(argc, argv);
    const char *default_argv[3] = { argv[0], "--play", "project.uireproj" };
    return zcsr_player_main(3, (char **)default_argv);
}
