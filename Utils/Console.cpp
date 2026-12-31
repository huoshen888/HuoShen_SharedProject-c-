#include "Console.h"
#include "utils.h"
#include <cstdio>
#include <cstdlib>
#include <iostream>

// 本模块是否已经接管过 stdio（接管后 CloseConsole 必须先还原，再释放控制台）
static bool g_ownStdio = false;

// 当前进程是否已经有可用的标准输出句柄。
// GUI 程序（无控制台）通常是 NULL，控制台程序哪怕重定向到管道也是有效句柄。
static bool HasStdOutput()
{
    const HANDLE h = ::GetStdHandle(STD_OUTPUT_HANDLE);
    return h != nullptr && h != INVALID_HANDLE_VALUE;
}

// 当前进程是否已挂接控制台。
// 注意：在 ConPTY / 无窗口终端等环境下 GetConsoleWindow() 可能返回 NULL，
// 所以补一条 GetConsoleOutputCP() != 0 的判断。
static bool IsConsoleAttached()
{
    if (::GetConsoleWindow() != nullptr) {
        return true;
    }
    return ::GetConsoleOutputCP() != 0;
}

// 把三个标准流重新绑定到当前控制台设备，返回 stdout 是否重定向成功
static bool RedirectStdio()
{
    // 注意：CONOUT$ 必须用 "w+"（同时请求 GENERIC_READ | GENERIC_WRITE），
    // 否则 UCRT 在 _O_U16TEXT + std::wcout 模式下调用 GetConsoleMode() 会因缺少读权限失败，
    // 导致回退成 WriteFile 直接输出原始 UTF-16LE 字节流而乱码。
    FILE* fp = nullptr;
    const errno_t outResult = ::freopen_s(&fp, "CONOUT$", "w+", stdout);
    (void)::freopen_s(&fp, "CONOUT$", "w+", stderr);
    (void)::freopen_s(&fp, "CONIN$", "r+", stdin);

    // 开启 C 与 C++ 流同步，保证 printf 和 std::cout 都能写入同一个控制台
    (void)std::ios::sync_with_stdio(true);
    std::cout.clear();
    std::cerr.clear();
    std::cin.clear();

    return outResult == 0;
}

static void RedirectStdioToNull()
{
    FILE* fp = nullptr;
    (void)::freopen_s(&fp, "NUL", "w", stdout);
    (void)::freopen_s(&fp, "NUL", "w", stderr);
    (void)::freopen_s(&fp, "NUL", "r", stdin);
    (void)std::ios::sync_with_stdio(true);
    std::cout.clear();
    std::cerr.clear();
    std::cin.clear();
}

namespace utils {

bool OpenConsole(const std::string& title)
{
    // 已经有控制台（比如从 cmd 启动）就不再分配，避免多开一个窗口
    bool allocated = false;
    if (!IsConsoleAttached()) {
        allocated = ::AllocConsole() != FALSE;
    }

    // 只有「本来没有标准输出」（GUI 程序）或「之前被本模块关过」才重定向，
    // 这样从 cmd 启动并重定向到文件/管道的程序不会被抢回控制台
    bool redirected = false;
    if (allocated || g_ownStdio || !HasStdOutput()) {
        redirected = RedirectStdio();
        g_ownStdio = true;
    }

    // 只在自己分配控制台时改代码页，避免污染父进程的 cmd 窗口
    if (allocated) {
        (void)::SetConsoleOutputCP(CP_UTF8);
        (void)::SetConsoleCP(CP_UTF8);
    }

    if (!title.empty()) {
        (void)SetConsoleTitleText(title);
    }

    return redirected || HasStdOutput();
}

void CloseConsole()
{
    if (!IsConsoleAttached()) {
        // 已经把标准流指向 NUL 的情况也要还原状态，保证之后还能重新 OpenConsole
        if (g_ownStdio) {
            g_ownStdio = false;
            RedirectStdioToNull();
        }
        return;
    }

    // 先让标准流指向 NUL，再释放控制台，避免之后 printf 访问失效句柄
    if (g_ownStdio) {
        g_ownStdio = false;
        RedirectStdioToNull();
    }
    (void)::FreeConsole();
}

bool HasConsole()
{
    return IsConsoleAttached();
}

bool SetConsoleTitleText(const std::string& title)
{
    if (!IsConsoleAttached()) {
        return false;
    }
    const std::wstring w = Utf8ToUtf16(title);
    if (w.empty()) {
        return false;
    }
    return ::SetConsoleTitleW(w.c_str()) != FALSE;
}

} // namespace utils
