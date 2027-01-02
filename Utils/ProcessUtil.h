#pragma once
// ============================================================================
//  ProcessUtil.h —— 进程与模块工具（仅依赖 Windows SDK）
//
//  约定：
//    * 位于 namespace utils，函数名英文 PascalCase
//    * 窄字符串参数/返回值一律按 UTF-8 处理，同时提供常用宽字符（UTF-16）重载
//    * 进程名、模块名匹配均不区分大小写
//    * 失败统一返回 0 / nullptr / false / 空串，输出参数在失败时清空，不抛异常
// ============================================================================
#include <windows.h>

#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace utils {

// ---------------------------------------------------------------------------
//  数据结构
// ---------------------------------------------------------------------------

// 模块信息（当前进程与跨进程查询共用）
struct ModuleInfo {
    HMODULE handle{nullptr}; // 模块句柄（当前进程内即模块基址）
    std::uintptr_t base{0};  // 模块基址
    std::size_t size{0};     // 模块映像大小（SizeOfImage，字节）
    std::string name;        // 模块名（UTF-8），如 "GameAssembly.dll"
    std::string path;        // 模块完整路径（UTF-8）
};

// PE 节区信息（如 ".text" / ".rdata"，配合 PatternScan 使用）
struct SectionInfo {
    std::uintptr_t base{0};  // 节区在内存中的起始地址
    std::size_t size{0};     // 节区虚拟大小（字节）
    std::string name;        // 节区名（最多 8 字符）
};

// 模块枚举回调：返回 false 表示提前中断遍历。
using ModuleVisitor = std::function<bool(const ModuleInfo& info)>;

// ---------------------------------------------------------------------------
//  进程查询
// ---------------------------------------------------------------------------

// 按进程名取 PID —— 对应易语言「进程_名取ID」。
// 用 CreateToolhelp32Snapshot 遍历系统进程，比较不区分大小写，
// processName 带不带 ".exe" 均可。
// 同名多进程时只取第一个命中的；找不到返回 0。
DWORD GetProcessIdByName(const std::wstring& processName);
DWORD GetProcessIdByName(const std::string& processName);

// 按进程名取所有同名进程的 PID 列表；找不到返回空数组。
std::vector<DWORD> GetProcessIdsByName(const std::wstring& processName);
std::vector<DWORD> GetProcessIdsByName(const std::string& processName);

// 判断指定 PID 的进程是否仍在运行。
bool IsProcessRunning(DWORD pid);

// 强制结束指定 PID 的进程。
bool KillProcess(DWORD pid, UINT exitCode = 0);

// 取当前宿主进程的可执行文件名（如 "Game.exe"，在 DLL 中同样返回宿主 EXE 名）。
// 窄版本返回 UTF-8，宽版本返回 UTF-16；失败返回空串。
std::string GetCurrentProcessName();
std::wstring GetCurrentProcessNameW();

// ---------------------------------------------------------------------------
//  当前模块（自身 EXE / DLL）
//
//  基于链接器伪变量 &__ImageBase：
//    * 在 EXE 中始终指向当前 EXE 自身
//    * 在 DLL 中始终指向当前 DLL 自身（区别于 GetModuleHandle(nullptr)）
//    * 不依赖模块文件名，且在手动映射 / 抹除 PE 头时也能自动回退计算大小
// ---------------------------------------------------------------------------

// 取自身模块句柄（EXE 返回自身 EXE，DLL 返回自身 DLL）。
HMODULE GetSelfModuleHandle();

// 取自身模块基址。
std::uintptr_t GetSelfModuleBase();

// 取自身模块大小（字节）：优先解析 PE 头，失败时自动回退 GetModuleInformation / VirtualQuery。
std::size_t GetSelfModuleSize();

// 取自身模块完整路径（UTF-8 / UTF-16）。
std::string GetSelfModulePath();
std::wstring GetSelfModulePathW();

// 一次性获取自身模块的句柄、基址、大小、模块名与路径。
bool GetSelfModuleInfo(ModuleInfo& out);

// ---------------------------------------------------------------------------
//  当前进程模块查询
// ---------------------------------------------------------------------------

// 按模块名取当前进程内已加载模块的句柄；moduleName 为空时返回当前进程主模块（.exe）。
HMODULE GetModuleHandleByName(const std::wstring& moduleName);
HMODULE GetModuleHandleByName(const std::string& moduleName);

// 根据当前进程内的任意代码/数据地址反查所属模块句柄（不增加模块引用计数）。
HMODULE GetModuleHandleByAddress(const void* address);

// 按模块名取当前进程内模块基址；未加载返回 0。
std::uintptr_t GetModuleBase(const std::wstring& moduleName);
std::uintptr_t GetModuleBase(const std::string& moduleName);

// 取当前进程内指定模块大小（字节）：
// 优先安全解析 PE 头 SizeOfImage，失败时回退 GetModuleInformation 与 VirtualQuery。
std::size_t GetModuleSize(HMODULE hModule);
std::size_t GetModuleSize(const std::wstring& moduleName);
std::size_t GetModuleSize(const std::string& moduleName);

// 取当前进程内指定模块的完整信息（句柄、基址、大小、名称、路径）。
bool GetModuleInfo(HMODULE hModule, ModuleInfo& out);
bool GetModuleInfo(const std::wstring& moduleName, ModuleInfo& out);
bool GetModuleInfo(const std::string& moduleName, ModuleInfo& out);

// 取当前进程内指定模块的某个 PE 节区范围（如 ".text"），区分大小写，失败返回 false。
bool GetModuleSection(HMODULE hModule, const std::string& sectionName, SectionInfo& out);

// ---------------------------------------------------------------------------
//  跨进程模块查询与枚举（基于 Toolhelp32 快照）
//  pid 传 0 表示当前进程。
// ---------------------------------------------------------------------------

// 枚举指定进程的所有模块。
// 返回值：true = 完整遍历结束；false = 回调中断或创建快照失败。
bool EnumModules(DWORD pid, const ModuleVisitor& visitor);

// 按模块名取指定进程内的模块信息（不区分大小写，需带扩展名如 "GameAssembly.dll"）。
bool GetProcessModuleInfo(DWORD pid, const std::wstring& moduleName, ModuleInfo& out);
bool GetProcessModuleInfo(DWORD pid, const std::string& moduleName, ModuleInfo& out);

// 便捷函数：按模块名取指定进程内的模块基址 / 大小；找不到返回 0。
std::uintptr_t GetProcessModuleBase(DWORD pid, const std::wstring& moduleName);
std::uintptr_t GetProcessModuleBase(DWORD pid, const std::string& moduleName);
std::size_t GetProcessModuleSize(DWORD pid, const std::wstring& moduleName);
std::size_t GetProcessModuleSize(DWORD pid, const std::string& moduleName);

} // namespace utils
