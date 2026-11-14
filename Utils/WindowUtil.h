#pragma once
// ============================================================================
//  WindowUtil.h —— 窗口增强（仅依赖 Windows SDK / user32）
//
//  约定：
//    * 标题、类名参数一律按 UTF-8 传入，比较时转成 UTF-16 用序数比较
//    * 所有查找都【不区分 ASCII / Unicode 大小写】，与 FindWindowW 的习惯一致
//    * 失败返回 nullptr / false，不会抛异常
// ============================================================================
#include <windows.h>

#include <functional>
#include <string>

namespace utils {

// ---------------------------------------------------------------------------
//  枚举顶层窗口
// ---------------------------------------------------------------------------

// 回调参数：hwnd / 标题(UTF-8) / 类名(UTF-8)；返回 false 表示提前结束。
using WindowVisitor =
    std::function<bool(HWND hwnd, const std::string& title, const std::string& className)>;

// 枚举所有顶层窗口（含不可见窗口）。
// 返回值：true = 枚举完整结束；false = 回调中断或 EnumWindows 失败。
bool EnumTopLevelWindows(const WindowVisitor& visitor);

// ---------------------------------------------------------------------------
//  查找窗口
// ---------------------------------------------------------------------------

// 标题全等匹配（不区分大小写），对应易语言「窗口_取句柄」的标题方式。
HWND FindWindowByTitle(const std::string& title);

// 标题子串匹配（不区分大小写）。
HWND FindWindowByTitleContains(const std::string& part);

// 类名全等匹配（不区分大小写）。
HWND FindWindowByClassName(const std::string& className);

// 类名子串匹配（不区分大小写）。
HWND FindWindowByClassNameContains(const std::string& part);

// ---------------------------------------------------------------------------
//  尺寸
// ---------------------------------------------------------------------------

// 取客户区矩形（left / top 恒为 0，宽高即客户区大小）；失败返回 false。
bool GetClientRectEx(HWND hwnd, RECT& out);

// ---------------------------------------------------------------------------
//  置顶
// ---------------------------------------------------------------------------

// topMost = true 置顶，false 取消置顶。
bool SetWindowTopMost(HWND hwnd, bool topMost);

// ---------------------------------------------------------------------------
//  DPI
//
//  注意：GetDpiForWindow 要求 Windows 10 1607+。
//  进程若没声明 Per-Monitor DPI 感知（manifest 里 dpiAware / dpiAwareness），
//  返回的是被系统虚拟化后的 DPI（通常是 96），缩放结果不代表真实像素。
// ---------------------------------------------------------------------------

// 取窗口所在显示器的 DPI；取不到时返回 96（按 100% 处理）。
UINT GetWindowDpi(HWND hwnd);

// 以 96 DPI 为基准，把逻辑值换算成该 DPI 下的像素值（四舍五入）。
int ScaleForDpi(int value, UINT dpi);

// 按窗口当前 DPI 换算。
int ScaleForWindow(int value, HWND hwnd);

} // namespace utils
