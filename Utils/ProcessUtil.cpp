#include "ProcessUtil.h"

#include "utils.h"

#include <psapi.h>
#include <tlhelp32.h>

#include <cstring>

#pragma comment(lib, "psapi.lib")

// MSVC 链接器自动提供的当前模块基址符号（EXE 中为 EXE 基址，DLL 中为 DLL 基址）
extern "C" IMAGE_DOS_HEADER __ImageBase;

namespace utils {

namespace {

// 统一补齐 ".exe" 后缀，便于进程名匹配
std::wstring NormalizeProcessName(const std::wstring& processName)
{
    std::wstring target = processName;
    const std::size_t n = target.size();
    if (n < 4 || _wcsicmp(target.c_str() + n - 4, L".exe") != 0) {
        target += L".exe";
    }
    return target;
}

// 从完整路径中提取文件名部分
std::string ExtractFileName(const std::string& fullPath)
{
    if (fullPath.empty()) {
        return std::string();
    }
    const std::size_t pos = fullPath.find_last_of("\\/");
    if (pos == std::string::npos) {
        return fullPath;
    }
    return fullPath.substr(pos + 1);
}

// 从完整路径中提取文件名部分（宽字符版本）
std::wstring ExtractFileNameW(const std::wstring& fullPath)
{
    if (fullPath.empty()) {
        return std::wstring();
    }
    const std::size_t pos = fullPath.find_last_of(L"\\/");
    if (pos == std::wstring::npos) {
        return fullPath;
    }
    return fullPath.substr(pos + 1);
}

// 动态缓冲调用 GetModuleFileNameW，避免超过 MAX_PATH 时被截断
std::wstring QueryModulePathW(HMODULE hModule)
{
    std::wstring buf(MAX_PATH, L'\0');
    for (;;) {
        ::SetLastError(ERROR_SUCCESS);
        const DWORD len = ::GetModuleFileNameW(hModule, &buf[0], static_cast<DWORD>(buf.size()));
        if (len == 0) {
            return std::wstring();
        }
        if (len < buf.size() && ::GetLastError() != ERROR_INSUFFICIENT_BUFFER) {
            buf.resize(len);
            return buf;
        }
        if (buf.size() >= 32768) {
            return std::wstring();
        }
        buf.resize(buf.size() * 2);
    }
}

// 纯 POD 辅助函数（不含 C++ 析构对象，允许直接使用 SEH）安全解析 PE 头 SizeOfImage
bool TryGetPeImageSize(const void* moduleBase, std::size_t& outSize)
{
    outSize = 0;
    if (moduleBase == nullptr) {
        return false;
    }

    __try {
        const auto base = reinterpret_cast<std::uintptr_t>(moduleBase);
        const auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(base);
        if (dos->e_magic != IMAGE_DOS_SIGNATURE) {
            return false;
        }
        if (dos->e_lfanew < 0 || dos->e_lfanew > 0x100000) {
            return false;
        }
        const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS*>(
            base + static_cast<std::size_t>(dos->e_lfanew));
        if (nt->Signature != IMAGE_NT_SIGNATURE) {
            return false;
        }
        if (nt->OptionalHeader.SizeOfImage == 0) {
            return false;
        }
        outSize = static_cast<std::size_t>(nt->OptionalHeader.SizeOfImage);
        return true;
    }
    __except (EXCEPTION_EXECUTE_HANDLER) {
        outSize = 0;
        return false;
    }
}

// 纯 POD 辅助函数安全解析指定名称的 PE 节区
bool TryGetPeSection(const void* moduleBase, const char* targetName, std::size_t targetLen,
                     std::uintptr_t& outBase, std::size_t& outSize)
{
    outBase = 0;
    outSize = 0;
    if (moduleBase == nullptr || targetName == nullptr || targetLen == 0 ||
        targetLen > IMAGE_SIZEOF_SHORT_NAME) {
        return false;
    }

    __try {
        const auto base = reinterpret_cast<std::uintptr_t>(moduleBase);
        const auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(base);
        if (dos->e_magic != IMAGE_DOS_SIGNATURE) {
            return false;
        }
        if (dos->e_lfanew < 0 || dos->e_lfanew > 0x100000) {
            return false;
        }
        const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS*>(
            base + static_cast<std::size_t>(dos->e_lfanew));
        if (nt->Signature != IMAGE_NT_SIGNATURE) {
            return false;
        }

        const WORD sectionCount = nt->FileHeader.NumberOfSections;
        const IMAGE_SECTION_HEADER* section = IMAGE_FIRST_SECTION(nt);
        for (WORD i = 0; i < sectionCount; ++i, ++section) {
            const char* secName = reinterpret_cast<const char*>(section->Name);
            std::size_t secLen = 0;
            while (secLen < IMAGE_SIZEOF_SHORT_NAME && secName[secLen] != '\0') {
                ++secLen;
            }
            if (secLen == targetLen && std::memcmp(secName, targetName, targetLen) == 0) {
                const std::size_t secSize = section->Misc.VirtualSize != 0
                                                ? static_cast<std::size_t>(section->Misc.VirtualSize)
                                                : static_cast<std::size_t>(section->SizeOfRawData);
                outBase = base + static_cast<std::size_t>(section->VirtualAddress);
                outSize = secSize;
                return true;
            }
        }
        return false;
    }
    __except (EXCEPTION_EXECUTE_HANDLER) {
        outBase = 0;
        outSize = 0;
        return false;
    }
}

// 通过 VirtualQuery 累加同一 AllocationBase 下的连续区域大小（兜底方案：抹头 / 手动映射）
std::size_t GetRegionSpanByVirtualQuery(const void* addressInModule)
{
    if (addressInModule == nullptr) {
        return 0;
    }

    MEMORY_BASIC_INFORMATION mbi{};
    if (::VirtualQuery(addressInModule, &mbi, sizeof(mbi)) == 0 || mbi.AllocationBase == nullptr) {
        return 0;
    }

    const PVOID allocBase = mbi.AllocationBase;
    std::uintptr_t curr = reinterpret_cast<std::uintptr_t>(allocBase);
    std::size_t totalSize = 0;

    while (::VirtualQuery(reinterpret_cast<LPCVOID>(curr), &mbi, sizeof(mbi)) != 0 &&
           mbi.AllocationBase == allocBase &&
           mbi.RegionSize > 0) {
        totalSize += mbi.RegionSize;
        const std::uintptr_t next = curr + mbi.RegionSize;
        if (next <= curr) {
            break;
        }
        curr = next;
    }
    return totalSize;
}

// 创建模块快照：遇到 ERROR_BAD_LENGTH（目标进程正在加载模块）时做有限次重试
HANDLE CreateModuleSnapshotWithRetry(DWORD pid)
{
    const DWORD targetPid = (pid == 0) ? ::GetCurrentProcessId() : pid;
    for (int attempt = 0; attempt < 5; ++attempt) {
        HANDLE snapshot = ::CreateToolhelp32Snapshot(
            TH32CS_SNAPMODULE | TH32CS_SNAPMODULE32, targetPid);
        if (snapshot != INVALID_HANDLE_VALUE) {
            return snapshot;
        }
        if (::GetLastError() != ERROR_BAD_LENGTH) {
            break;
        }
    }
    return INVALID_HANDLE_VALUE;
}

ModuleInfo MakeModuleInfoFromEntry(const MODULEENTRY32W& entry)
{
    ModuleInfo info;
    info.handle = entry.hModule;
    info.base = reinterpret_cast<std::uintptr_t>(entry.modBaseAddr);
    info.size = static_cast<std::size_t>(entry.modBaseSize);
    info.name = Utf16ToUtf8(entry.szModule);
    info.path = Utf16ToUtf8(entry.szExePath);
    return info;
}

} // anonymous namespace

// ---------------------------------------------------------------------------
//  进程查询
// ---------------------------------------------------------------------------

DWORD GetProcessIdByName(const std::wstring& processName)
{
    if (processName.empty()) {
        return 0;
    }

    const std::wstring target = NormalizeProcessName(processName);
    HANDLE snapshot = ::CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snapshot == INVALID_HANDLE_VALUE) {
        return 0;
    }

    DWORD pid = 0;
    PROCESSENTRY32W entry{};
    entry.dwSize = sizeof(entry);
    if (::Process32FirstW(snapshot, &entry)) {
        do {
            if (_wcsicmp(entry.szExeFile, target.c_str()) == 0) {
                pid = entry.th32ProcessID; // 同名多进程：取第一个命中的
                break;
            }
        } while (::Process32NextW(snapshot, &entry));
    }

    ::CloseHandle(snapshot);
    return pid;
}

DWORD GetProcessIdByName(const std::string& processName)
{
    if (processName.empty()) {
        return 0;
    }
    return GetProcessIdByName(Utf8ToUtf16(processName));
}

std::vector<DWORD> GetProcessIdsByName(const std::wstring& processName)
{
    std::vector<DWORD> pids;
    if (processName.empty()) {
        return pids;
    }

    const std::wstring target = NormalizeProcessName(processName);
    HANDLE snapshot = ::CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snapshot == INVALID_HANDLE_VALUE) {
        return pids;
    }

    PROCESSENTRY32W entry{};
    entry.dwSize = sizeof(entry);
    if (::Process32FirstW(snapshot, &entry)) {
        do {
            if (_wcsicmp(entry.szExeFile, target.c_str()) == 0) {
                pids.push_back(entry.th32ProcessID);
            }
        } while (::Process32NextW(snapshot, &entry));
    }

    ::CloseHandle(snapshot);
    return pids;
}

std::vector<DWORD> GetProcessIdsByName(const std::string& processName)
{
    if (processName.empty()) {
        return {};
    }
    return GetProcessIdsByName(Utf8ToUtf16(processName));
}

bool IsProcessRunning(DWORD pid)
{
    if (pid == 0) {
        return false;
    }

    HANDLE hProcess = ::OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (hProcess == nullptr) {
        // 目标进程权限更高时 OpenProcess 返回 ACCESS_DENIED，说明进程本身仍在运行
        return ::GetLastError() == ERROR_ACCESS_DENIED;
    }

    DWORD exitCode = 0;
    const bool alive = (::GetExitCodeProcess(hProcess, &exitCode) != FALSE) &&
                       (exitCode == STILL_ACTIVE);
    ::CloseHandle(hProcess);
    return alive;
}

bool KillProcess(DWORD pid, UINT exitCode)
{
    if (pid == 0) {
        return false;
    }

    HANDLE hProcess = ::OpenProcess(PROCESS_TERMINATE, FALSE, pid);
    if (hProcess == nullptr) {
        return false;
    }

    const bool ok = (::TerminateProcess(hProcess, exitCode) != FALSE);
    const DWORD err = ok ? ERROR_SUCCESS : ::GetLastError();
    ::CloseHandle(hProcess);
    if (!ok) {
        ::SetLastError(err);
    }
    return ok;
}

std::wstring GetCurrentProcessNameW()
{
    return ExtractFileNameW(QueryModulePathW(nullptr));
}

std::string GetCurrentProcessName()
{
    return Utf16ToUtf8(GetCurrentProcessNameW());
}

// ---------------------------------------------------------------------------
//  当前模块（自身 EXE / DLL）
// ---------------------------------------------------------------------------

HMODULE GetSelfModuleHandle()
{
    return reinterpret_cast<HMODULE>(&__ImageBase);
}

std::uintptr_t GetSelfModuleBase()
{
    return reinterpret_cast<std::uintptr_t>(&__ImageBase);
}

std::size_t GetSelfModuleSize()
{
    return GetModuleSize(GetSelfModuleHandle());
}

std::wstring GetSelfModulePathW()
{
    return QueryModulePathW(GetSelfModuleHandle());
}

std::string GetSelfModulePath()
{
    return Utf16ToUtf8(GetSelfModulePathW());
}

bool GetSelfModuleInfo(ModuleInfo& out)
{
    return GetModuleInfo(GetSelfModuleHandle(), out);
}

// ---------------------------------------------------------------------------
//  当前进程模块查询
// ---------------------------------------------------------------------------

HMODULE GetModuleHandleByName(const std::wstring& moduleName)
{
    if (moduleName.empty()) {
        return ::GetModuleHandleW(nullptr);
    }
    return ::GetModuleHandleW(moduleName.c_str());
}

HMODULE GetModuleHandleByName(const std::string& moduleName)
{
    if (moduleName.empty()) {
        return ::GetModuleHandleW(nullptr);
    }
    const std::wstring wide = Utf8ToUtf16(moduleName);
    if (wide.empty()) {
        return nullptr;
    }
    return ::GetModuleHandleW(wide.c_str());
}

HMODULE GetModuleHandleByAddress(const void* address)
{
    if (address == nullptr) {
        return nullptr;
    }

    HMODULE hModule = nullptr;
    if (::GetModuleHandleExW(
            GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
            reinterpret_cast<LPCWSTR>(address),
            &hModule)) {
        return hModule;
    }
    return nullptr;
}

std::uintptr_t GetModuleBase(const std::wstring& moduleName)
{
    return reinterpret_cast<std::uintptr_t>(GetModuleHandleByName(moduleName));
}

std::uintptr_t GetModuleBase(const std::string& moduleName)
{
    return reinterpret_cast<std::uintptr_t>(GetModuleHandleByName(moduleName));
}

std::size_t GetModuleSize(HMODULE hModule)
{
    if (hModule == nullptr) {
        return 0;
    }

    // 1. 优先安全解析 PE 头（最快，且支持手动映射但未抹头的模块）
    std::size_t imageSize = 0;
    if (TryGetPeImageSize(hModule, imageSize)) {
        return imageSize;
    }

    // 2. 回退到 PSAPI（读取 PEB 模块表，支持已抹头的常规加载模块）
    MODULEINFO modInfo{};
    if (::GetModuleInformation(::GetCurrentProcess(), hModule, &modInfo, sizeof(modInfo)) &&
        modInfo.SizeOfImage > 0) {
        return static_cast<std::size_t>(modInfo.SizeOfImage);
    }

    // 3. 最终兜底：通过 VirtualQuery 按 AllocationBase 累加（支持无痕注入且抹头场景）
    return GetRegionSpanByVirtualQuery(hModule);
}

std::size_t GetModuleSize(const std::wstring& moduleName)
{
    return GetModuleSize(GetModuleHandleByName(moduleName));
}

std::size_t GetModuleSize(const std::string& moduleName)
{
    return GetModuleSize(GetModuleHandleByName(moduleName));
}

bool GetModuleInfo(HMODULE hModule, ModuleInfo& out)
{
    out = ModuleInfo{};
    if (hModule == nullptr) {
        return false;
    }

    const std::size_t size = GetModuleSize(hModule);
    if (size == 0) {
        return false;
    }

    out.handle = hModule;
    out.base = reinterpret_cast<std::uintptr_t>(hModule);
    out.size = size;

    const std::wstring widePath = QueryModulePathW(hModule);
    if (!widePath.empty()) {
        out.path = Utf16ToUtf8(widePath);
        out.name = ExtractFileName(out.path);
    }
    return true;
}

bool GetModuleInfo(const std::wstring& moduleName, ModuleInfo& out)
{
    out = ModuleInfo{};
    return GetModuleInfo(GetModuleHandleByName(moduleName), out);
}

bool GetModuleInfo(const std::string& moduleName, ModuleInfo& out)
{
    out = ModuleInfo{};
    return GetModuleInfo(GetModuleHandleByName(moduleName), out);
}

bool GetModuleSection(HMODULE hModule, const std::string& sectionName, SectionInfo& out)
{
    out = SectionInfo{};
    if (hModule == nullptr || sectionName.empty()) {
        return false;
    }

    std::uintptr_t secBase = 0;
    std::size_t secSize = 0;
    if (!TryGetPeSection(hModule, sectionName.c_str(), sectionName.size(), secBase, secSize)) {
        return false;
    }

    out.base = secBase;
    out.size = secSize;
    out.name = sectionName;
    return true;
}

// ---------------------------------------------------------------------------
//  跨进程模块查询与枚举
// ---------------------------------------------------------------------------

bool EnumModules(DWORD pid, const ModuleVisitor& visitor)
{
    if (!visitor) {
        return false;
    }

    HANDLE snapshot = CreateModuleSnapshotWithRetry(pid);
    if (snapshot == INVALID_HANDLE_VALUE) {
        return false;
    }

    bool completed = true;
    MODULEENTRY32W entry{};
    entry.dwSize = sizeof(entry);
    if (::Module32FirstW(snapshot, &entry)) {
        do {
            if (!visitor(MakeModuleInfoFromEntry(entry))) {
                completed = false;
                break;
            }
        } while (::Module32NextW(snapshot, &entry));
    }

    ::CloseHandle(snapshot);
    return completed;
}

bool GetProcessModuleInfo(DWORD pid, const std::wstring& moduleName, ModuleInfo& out)
{
    out = ModuleInfo{};
    if (moduleName.empty()) {
        return false;
    }

    HANDLE snapshot = CreateModuleSnapshotWithRetry(pid);
    if (snapshot == INVALID_HANDLE_VALUE) {
        return false;
    }

    bool found = false;
    MODULEENTRY32W entry{};
    entry.dwSize = sizeof(entry);
    if (::Module32FirstW(snapshot, &entry)) {
        do {
            if (_wcsicmp(entry.szModule, moduleName.c_str()) == 0) {
                out = MakeModuleInfoFromEntry(entry);
                found = true;
                break;
            }
        } while (::Module32NextW(snapshot, &entry));
    }

    ::CloseHandle(snapshot);
    return found;
}

bool GetProcessModuleInfo(DWORD pid, const std::string& moduleName, ModuleInfo& out)
{
    out = ModuleInfo{};
    if (moduleName.empty()) {
        return false;
    }
    const std::wstring wide = Utf8ToUtf16(moduleName);
    if (wide.empty()) {
        return false;
    }
    return GetProcessModuleInfo(pid, wide, out);
}

std::uintptr_t GetProcessModuleBase(DWORD pid, const std::wstring& moduleName)
{
    ModuleInfo info;
    return GetProcessModuleInfo(pid, moduleName, info) ? info.base : 0;
}

std::uintptr_t GetProcessModuleBase(DWORD pid, const std::string& moduleName)
{
    ModuleInfo info;
    return GetProcessModuleInfo(pid, moduleName, info) ? info.base : 0;
}

std::size_t GetProcessModuleSize(DWORD pid, const std::wstring& moduleName)
{
    ModuleInfo info;
    return GetProcessModuleInfo(pid, moduleName, info) ? info.size : 0;
}

std::size_t GetProcessModuleSize(DWORD pid, const std::string& moduleName)
{
    ModuleInfo info;
    return GetProcessModuleInfo(pid, moduleName, info) ? info.size : 0;
}

} // namespace utils
