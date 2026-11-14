#include "WindowUtil.h"

#include "utils.h"

// 与 utils.cpp 的做法一致，链接需求写在源码里
#pragma comment(lib, "user32.lib")

namespace utils {

namespace {

// UTF-8 → UTF-16 的字符串比较都走序数比较，避免受当前区域设置影响
bool EqualsNoCase(const std::wstring& a, const std::wstring& b)
{
    if (a.size() != b.size()) {
        return false;
    }
    if (a.empty()) {
        return true;
    }
    return ::CompareStringOrdinal(a.c_str(), static_cast<int>(a.size()),
                                  b.c_str(), static_cast<int>(b.size()), TRUE) == CSTR_EQUAL;
}

bool ContainsNoCase(const std::wstring& text, const std::wstring& part)
{
    if (part.empty()) {
        return true;
    }
    if (part.size() > text.size()) {
        return false;
    }

    const int partLen = static_cast<int>(part.size());
    for (std::size_t i = 0; i + part.size() <= text.size(); ++i) {
        if (::CompareStringOrdinal(text.c_str() + i, partLen, part.c_str(), partLen, TRUE)
            == CSTR_EQUAL) {
            return true;
        }
    }
    return false;
}

enum class MatchMode {
    ExactTitle,
    ContainsTitle,
    ExactClass,
    ContainsClass
};

struct FindContext {
    MatchMode mode{MatchMode::ExactTitle};
    std::wstring target;
    HWND found{nullptr};
};

// 拿某个窗口的标题或类名（UTF-16），按模式比较
bool WindowMatches(HWND hwnd, const FindContext& ctx)
{
    if (ctx.mode == MatchMode::ExactTitle || ctx.mode == MatchMode::ContainsTitle) {
        const std::wstring title = Utf8ToUtf16(GetWindowTitle(hwnd));
        return ctx.mode == MatchMode::ExactTitle ? EqualsNoCase(title, ctx.target)
                                                 : ContainsNoCase(title, ctx.target);
    }

    const std::wstring cls = Utf8ToUtf16(GetWindowClassName(hwnd));
    return ctx.mode == MatchMode::ExactClass ? EqualsNoCase(cls, ctx.target)
                                             : ContainsNoCase(cls, ctx.target);
}

BOOL CALLBACK FindProc(HWND hwnd, LPARAM param)
{
    FindContext* ctx = reinterpret_cast<FindContext*>(param);
    if (WindowMatches(hwnd, *ctx)) {
        ctx->found = hwnd;
        return FALSE; // 找到即停
    }
    return TRUE;
}

// 统一的查找入口：走 EnumWindows，找不到返回 nullptr
HWND FindWindowInternal(MatchMode mode, const std::string& target)
{
    if (target.empty()) {
        return nullptr;
    }

    FindContext ctx;
    ctx.mode = mode;
    ctx.target = Utf8ToUtf16(target);
    if (ctx.target.empty()) {
        return nullptr;
    }

    (void)::EnumWindows(&FindProc, reinterpret_cast<LPARAM>(&ctx));
    return ctx.found;
}

struct EnumContext {
    const WindowVisitor* visitor{nullptr};
    bool completed{true};
};

BOOL CALLBACK EnumProc(HWND hwnd, LPARAM param)
{
    EnumContext* ctx = reinterpret_cast<EnumContext*>(param);
    if (!(*ctx->visitor)(hwnd, GetWindowTitle(hwnd), GetWindowClassName(hwnd))) {
        ctx->completed = false;
        return FALSE;
    }
    return TRUE;
}

} // anonymous namespace

// ---------------------------------------------------------------------------
//  枚举顶层窗口
// ---------------------------------------------------------------------------
bool EnumTopLevelWindows(const WindowVisitor& visitor)
{
    if (!visitor) {
        return false;
    }

    EnumContext ctx;
    ctx.visitor = &visitor;
    if (::EnumWindows(&EnumProc, reinterpret_cast<LPARAM>(&ctx)) == FALSE) {
        return false;
    }
    return ctx.completed;
}

// ---------------------------------------------------------------------------
//  查找窗口
// ---------------------------------------------------------------------------
HWND FindWindowByTitle(const std::string& title)
{
    return FindWindowInternal(MatchMode::ExactTitle, title);
}

HWND FindWindowByTitleContains(const std::string& part)
{
    return FindWindowInternal(MatchMode::ContainsTitle, part);
}

HWND FindWindowByClassName(const std::string& className)
{
    return FindWindowInternal(MatchMode::ExactClass, className);
}

HWND FindWindowByClassNameContains(const std::string& part)
{
    return FindWindowInternal(MatchMode::ContainsClass, part);
}

// ---------------------------------------------------------------------------
//  尺寸
// ---------------------------------------------------------------------------
bool GetClientRectEx(HWND hwnd, RECT& out)
{
    if (hwnd == nullptr) {
        return false;
    }

    RECT rect{};
    if (::GetClientRect(hwnd, &rect) == FALSE) {
        return false;
    }
    out = rect;
    return true;
}

// ---------------------------------------------------------------------------
//  置顶
// ---------------------------------------------------------------------------
bool SetWindowTopMost(HWND hwnd, bool topMost)
{
    if (hwnd == nullptr) {
        return false;
    }
    return ::SetWindowPos(hwnd, topMost ? HWND_TOPMOST : HWND_NOTOPMOST, 0, 0, 0, 0,
                          SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE) != FALSE;
}

// ---------------------------------------------------------------------------
//  DPI
// ---------------------------------------------------------------------------
UINT GetWindowDpi(HWND hwnd)
{
    if (hwnd == nullptr) {
        return 96;
    }
    const UINT dpi = ::GetDpiForWindow(hwnd);
    return dpi != 0 ? dpi : 96;
}

int ScaleForDpi(int value, UINT dpi)
{
    if (dpi == 0) {
        dpi = 96;
    }
    return ::MulDiv(value, static_cast<int>(dpi), 96);
}

int ScaleForWindow(int value, HWND hwnd)
{
    return ScaleForDpi(value, GetWindowDpi(hwnd));
}

} // namespace utils
