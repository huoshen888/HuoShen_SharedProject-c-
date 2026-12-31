#include "utils.h"

#include <algorithm>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <shlobj.h>

// 窗口函数依赖 user32，注册表依赖 advapi32，特定目录依赖 shell32 / ole32（与 MD5.h 的做法保持一致）
#pragma comment(lib, "user32.lib")
#pragma comment(lib, "advapi32.lib")
#pragma comment(lib, "shell32.lib")
#pragma comment(lib, "ole32.lib")

namespace utils {

namespace {

// 多字节 → 宽字符。codePage 传 CP_UTF8 或 CP_ACP。
std::wstring MultiByteToWide(const std::string& src, UINT codePage)
{
    if (src.empty())
        return std::wstring();

    const int n = MultiByteToWideChar(codePage, 0, src.c_str(),
                                      static_cast<int>(src.size()), nullptr, 0);
    if (n <= 0)
        return std::wstring();

    std::wstring dst(static_cast<size_t>(n), L'\0');
    MultiByteToWideChar(codePage, 0, src.c_str(), static_cast<int>(src.size()),
                        &dst[0], n);
    return dst;
}

// 宽字符 → 多字节。codePage 传 CP_UTF8 或 CP_ACP。
std::string WideToMultiByte(const std::wstring& src, UINT codePage)
{
    if (src.empty())
        return std::string();

    const int n = WideCharToMultiByte(codePage, 0, src.c_str(),
                                      static_cast<int>(src.size()),
                                      nullptr, 0, nullptr, nullptr);
    if (n <= 0)
        return std::string();

    std::string dst(static_cast<size_t>(n), '\0');
    WideCharToMultiByte(codePage, 0, src.c_str(), static_cast<int>(src.size()),
                        &dst[0], n, nullptr, nullptr);
    return dst;
}

// 单个十六进制字符 → 数值，非法返回 -1。
int HexCharValue(char c)
{
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

// 打开注册表子键，失败返回 nullptr。
// 写操作走 RegCreateKeyEx，子键不存在时自动创建（对应易语言「写注册表项」）。
HKEY OpenRegKey(HKEY root, const std::wstring& subKey, REGSAM view, bool forWrite)
{
    HKEY hKey = nullptr;
    const REGSAM access = (forWrite ? KEY_WRITE : KEY_READ) | view;
    LONG ret;
    if (forWrite)
    {
        ret = RegCreateKeyExW(root, subKey.c_str(), 0, nullptr,
                              REG_OPTION_NON_VOLATILE, access, nullptr, &hKey, nullptr);
    }
    else
    {
        ret = RegOpenKeyExW(root, subKey.c_str(), 0, access, &hKey);
    }
    return ret == ERROR_SUCCESS ? hKey : nullptr;
}

// 确保非空目录路径以反斜杠结尾。
std::wstring EnsureTrailingBackslashW(std::wstring path)
{
    if (!path.empty() && path.back() != L'\\' && path.back() != L'/')
        path.push_back(L'\\');
    return path;
}

// 通过 Known Folder API 获取系统/用户特定目录（UTF-16，结尾带反斜杠）。
std::wstring GetKnownFolderDirectoryW(REFKNOWNFOLDERID folderId)
{
    PWSTR rawPath = nullptr;
    if (FAILED(SHGetKnownFolderPath(folderId, 0, nullptr, &rawPath)) || rawPath == nullptr)
        return std::wstring();

    std::wstring path(rawPath);
    CoTaskMemFree(rawPath);
    return EnsureTrailingBackslashW(std::move(path));
}

} // anonymous namespace

// ---------------------------------------------------------------------------
bool isBadPtr(uintptr_t ptr)
{
    return (bool)(ptr < 0x10000 || ptr > 0x7FFFFFF00000 || ptr % sizeof(uintptr_t));
}

// ---------------------------------------------------------------------------
//  字符串格式化
// ---------------------------------------------------------------------------
std::string Format(const char* fmt, ...)
{
    if (fmt == nullptr)
        return std::string();

    va_list args;
    va_start(args, fmt);

    // 第一遍：只探长度（不写缓冲区）
    va_list argsCopy;
    va_copy(argsCopy, args);
    const int len = vsnprintf(nullptr, 0, fmt, argsCopy);
    va_end(argsCopy);

    if (len <= 0)
    {
        va_end(args);
        return std::string();
    }

    // 第二遍：真正写入。缓冲多留 1 字节给结尾 '\0'
    std::string result(static_cast<size_t>(len) + 1, '\0');
    vsnprintf(&result[0], static_cast<size_t>(len) + 1, fmt, args);
    va_end(args);

    result.resize(static_cast<size_t>(len));
    return result;
}

// ---------------------------------------------------------------------------
//  编码转换
// ---------------------------------------------------------------------------
std::wstring Utf8ToUtf16(const std::string& utf8)
{
    return MultiByteToWide(utf8, CP_UTF8);
}

std::string Utf16ToUtf8(const std::wstring& utf16)
{
    return WideToMultiByte(utf16, CP_UTF8);
}

std::string Utf16ToAnsi(const std::wstring& utf16)
{
    return WideToMultiByte(utf16, CP_ACP);
}

std::wstring AnsiToUtf16(const std::string& ansi)
{
    return MultiByteToWide(ansi, CP_ACP);
}

std::string AnsiToUtf8(const std::string& ansi)
{
    return Utf16ToUtf8(AnsiToUtf16(ansi));
}

std::string Utf8ToAnsi(const std::string& utf8)
{
    return Utf16ToAnsi(Utf8ToUtf16(utf8));
}
std::wstring StringToWstring(const std::string& str)
{
    return MultiByteToWide(str, CP_UTF8);
}
// ---------------------------------------------------------------------------
//  时间
// ---------------------------------------------------------------------------
std::uint64_t GetUnixTime()
{
    return static_cast<std::uint64_t>(std::time(nullptr));
}

std::string SecondsToDayString(std::uint64_t seconds)
{
    const std::uint64_t days  = seconds / 86400;
    const std::uint64_t hours = (seconds % 86400) / 3600;
    const std::uint64_t mins  = (seconds % 3600) / 60;
    const std::uint64_t secs  = seconds % 60;

    return Format("%02llu天%02llu时%02llu分%02llu秒",
                  static_cast<unsigned long long>(days),
                  static_cast<unsigned long long>(hours),
                  static_cast<unsigned long long>(mins),
                  static_cast<unsigned long long>(secs));
}

std::string SecondsToHourString(std::uint64_t seconds)
{
    const std::uint64_t hours = seconds / 3600;
    const std::uint64_t mins  = (seconds % 3600) / 60;
    const std::uint64_t secs  = seconds % 60;

    return Format("%02llu小时%02llu分%02llu秒",
                  static_cast<unsigned long long>(hours),
                  static_cast<unsigned long long>(mins),
                  static_cast<unsigned long long>(secs));
}

// ---------------------------------------------------------------------------
//  进制 / 十六进制
// ---------------------------------------------------------------------------
std::string Int64ToBase36(std::int64_t value)
{
    const char kDigits[] = "0123456789abcdefghijklmnopqrstuvwxyz";

    // 取绝对值时避开 INT64_MIN 取反溢出
    const bool negative = value < 0;
    std::uint64_t mag = negative
        ? static_cast<std::uint64_t>(-(value + 1)) + 1
        : static_cast<std::uint64_t>(value);

    std::string result;
    do
    {
        result.insert(result.begin(), kDigits[mag % 36]);
        mag /= 36;
    } while (mag > 0);

    if (negative)
        result.insert(result.begin(), '-');
    return result;
}

std::string BytesToHex(const char* data, int len)
{
    static const char kHex[] = "0123456789abcdef";

    if (data == nullptr || len <= 0)
        return std::string();

    std::string result;
    result.reserve(static_cast<size_t>(len) * 2);
    for (int i = 0; i < len; ++i)
    {
        const unsigned char b = static_cast<unsigned char>(data[i]);
        result.push_back(kHex[b >> 4]);
        result.push_back(kHex[b & 0x0F]);
    }
    return result;
}

bool HexToBytes(const std::string& hex, std::vector<std::uint8_t>& out)
{
    out.clear();

    // 允许字符串开头 / 每个字节前出现 0x 或 0X
    int high = -1;
    for (size_t i = 0; i < hex.size(); ++i)
    {
        const char c = hex[i];

        // 跳过空白分隔
        if (c == ' ' || c == '\t' || c == '\r' || c == '\n')
            continue;

        // 0x 前缀：仅在一个字节的起始位置生效
        if (high < 0 && c == '0' && i + 1 < hex.size()
            && (hex[i + 1] == 'x' || hex[i + 1] == 'X'))
        {
            ++i;
            continue;
        }

        const int v = HexCharValue(c);
        if (v < 0)
        {
            out.clear();
            return false;
        }

        if (high < 0)
        {
            high = v;
        }
        else
        {
            out.push_back(static_cast<std::uint8_t>((high << 4) | v));
            high = -1;
        }
    }

    // 最后还剩半字节 → 十六进制位数为奇数，非法
    if (high >= 0)
    {
        out.clear();
        return false;
    }
    return true;
}

// ---------------------------------------------------------------------------
//  注册表
// ---------------------------------------------------------------------------
bool RegReadString(HKEY root, const std::wstring& subKey, const std::wstring& valueName,
                   std::string& out, const std::string& defaultValue, REGSAM view)
{
    out = defaultValue;

    HKEY hKey = OpenRegKey(root, subKey, view, false);
    if (hKey == nullptr)
        return false;

    bool ok = false;
    DWORD type = 0;
    DWORD size = 0;
    if (RegQueryValueExW(hKey, valueName.c_str(), nullptr, &type, nullptr, &size) == ERROR_SUCCESS
        && (type == REG_SZ || type == REG_EXPAND_SZ)
        && size >= sizeof(wchar_t))
    {
        std::wstring buf(size / sizeof(wchar_t), L'\0');
        if (RegQueryValueExW(hKey, valueName.c_str(), nullptr, &type,
                             reinterpret_cast<LPBYTE>(&buf[0]), &size) == ERROR_SUCCESS)
        {
            // 去掉 REG_SZ 结尾的 NUL
            size_t len = size / sizeof(wchar_t);
            while (len > 0 && buf[len - 1] == L'\0')
                --len;

            out = Utf16ToUtf8(std::wstring(buf.c_str(), len));
            ok = true;
        }
    }

    RegCloseKey(hKey);
    return ok;
}

bool RegWriteString(HKEY root, const std::wstring& subKey, const std::wstring& valueName,
                    const std::string& value, REGSAM view)
{
    HKEY hKey = OpenRegKey(root, subKey, view, true);
    if (hKey == nullptr)
        return false;

    const std::wstring w = Utf8ToUtf16(value);
    const DWORD bytes = static_cast<DWORD>((w.size() + 1) * sizeof(wchar_t));
    const bool ok = RegSetValueExW(hKey, valueName.c_str(), 0, REG_SZ,
                                   reinterpret_cast<const BYTE*>(w.c_str()),
                                   bytes) == ERROR_SUCCESS;
    RegCloseKey(hKey);
    return ok;
}

std::string RegReadString(HKEY root, const std::string& subKey,
                              const std::string& valueName,
                              const std::string& defaultValue, REGSAM view)
{
    // 入口按共享工程约定收 UTF-8；A 版 API 只认 ANSI，所以先把键名/值名
    // 降成 ANSI（中文系统即 GBK）再传进去。键名或值名里有 ANSI 表示不了的
    // 字符时转换结果为空串，直接走默认值，避免拿错误的名字去查注册表。
    const std::string ansiSubKey = Utf8ToAnsi(subKey);
    const std::string ansiName = Utf8ToAnsi(valueName);
    if ((!subKey.empty() && ansiSubKey.empty()) ||
        (!valueName.empty() && ansiName.empty())) {
        return defaultValue;
    }

    // RRF_RT_REG_SZ 限制只能读取字符串类型；视图标志决定读 32/64 位注册表
    const DWORD flags = RRF_RT_REG_SZ |
        ((view & KEY_WOW64_32KEY) ? RRF_SUBKEY_WOW6432KEY : RRF_SUBKEY_WOW6464KEY);

    // 第一趟不传缓冲区，只取所需的字节大小（dataSize 含结尾 '\0'）
    DWORD dataSize = 0;
    LSTATUS status = RegGetValueA(root, ansiSubKey.c_str(), ansiName.c_str(),
                                   flags, nullptr, nullptr, &dataSize);
    if (status != ERROR_SUCCESS || dataSize == 0) {
        return defaultValue;
    }

    // 第二趟真正读数据：缓冲区按 dataSize 分配（正好含结尾 '\0' 的位置），
    // 保证 API 的写入完全落在 string 的合法内存里
    std::string result(dataSize, '\0');
    DWORD bufferSize = dataSize;
    status = RegGetValueA(root, ansiSubKey.c_str(), ansiName.c_str(),
                          flags, nullptr, &result[0], &bufferSize);
    if (status != ERROR_SUCCESS) {
        return defaultValue;
    }

    // 去掉结尾 '\0'（以及不规范的值里可能写入的多余 '\0'）
    result.resize(strlen(result.c_str()));

    // 数据按系统 ANSI（中文系统即 GBK）解释，统一转换成 UTF-8 返回
    return AnsiToUtf8(result);
}

bool RegReadDword(HKEY root, const std::wstring& subKey, const std::wstring& valueName,
                  DWORD& out, DWORD defaultValue, REGSAM view)
{
    out = defaultValue;

    HKEY hKey = OpenRegKey(root, subKey, view, false);
    if (hKey == nullptr)
        return false;

    bool ok = false;
    DWORD type = 0;
    DWORD size = sizeof(DWORD);
    DWORD value = 0;
    if (RegQueryValueExW(hKey, valueName.c_str(), nullptr, &type,
                         reinterpret_cast<LPBYTE>(&value), &size) == ERROR_SUCCESS
        && type == REG_DWORD && size == sizeof(DWORD))
    {
        out = value;
        ok = true;
    }

    RegCloseKey(hKey);
    return ok;
}

bool RegWriteDword(HKEY root, const std::wstring& subKey, const std::wstring& valueName,
                   DWORD value, REGSAM view)
{
    HKEY hKey = OpenRegKey(root, subKey, view, true);
    if (hKey == nullptr)
        return false;

    const bool ok = RegSetValueExW(hKey, valueName.c_str(), 0, REG_DWORD,
                                   reinterpret_cast<const BYTE*>(&value),
                                   sizeof(value)) == ERROR_SUCCESS;
    RegCloseKey(hKey);
    return ok;
}

bool RegReadBinary(HKEY root, const std::wstring& subKey, const std::wstring& valueName,
                   std::vector<std::uint8_t>& out, REGSAM view)
{
    out.clear();

    HKEY hKey = OpenRegKey(root, subKey, view, false);
    if (hKey == nullptr)
        return false;

    bool ok = false;
    DWORD type = 0;
    DWORD size = 0;
    if (RegQueryValueExW(hKey, valueName.c_str(), nullptr, &type, nullptr, &size) == ERROR_SUCCESS
        && type == REG_BINARY && size > 0)
    {
        std::vector<std::uint8_t> buf(size);
        if (RegQueryValueExW(hKey, valueName.c_str(), nullptr, &type,
                             reinterpret_cast<LPBYTE>(buf.data()), &size) == ERROR_SUCCESS)
        {
            buf.resize(size);
            out.swap(buf);
            ok = true;
        }
    }

    RegCloseKey(hKey);
    return ok;
}

bool RegWriteBinary(HKEY root, const std::wstring& subKey, const std::wstring& valueName,
                    const std::uint8_t* data, DWORD size, REGSAM view)
{
    if (data == nullptr || size == 0)
        return false;

    HKEY hKey = OpenRegKey(root, subKey, view, true);
    if (hKey == nullptr)
        return false;

    const bool ok = RegSetValueExW(hKey, valueName.c_str(), 0, REG_BINARY,
                                   reinterpret_cast<const BYTE*>(data),
                                   size) == ERROR_SUCCESS;
    RegCloseKey(hKey);
    return ok;
}

// ---------------------------------------------------------------------------
//  窗口
// ---------------------------------------------------------------------------
std::string GetWindowTitle(HWND hwnd)
{
    if (hwnd == nullptr || !IsWindow(hwnd))
        return std::string();

    const int len = GetWindowTextLengthW(hwnd);
    if (len <= 0)
        return std::string();

    std::wstring buf(static_cast<size_t>(len) + 1, L'\0');
    GetWindowTextW(hwnd, &buf[0], len + 1);
    buf.resize(static_cast<size_t>(len));
    return Utf16ToUtf8(buf);
}

std::string GetWindowClassName(HWND hwnd)
{
    if (hwnd == nullptr || !IsWindow(hwnd))
        return std::string();

    wchar_t buf[256] = {};
    const int len = GetClassNameW(hwnd, buf, static_cast<int>(_countof(buf)));
    if (len <= 0)
        return std::string();

    return Utf16ToUtf8(std::wstring(buf, static_cast<size_t>(len)));
}

bool CloseWindow(HWND hwnd)
{
    if (hwnd == nullptr)
        return false;
    return PostMessageW(hwnd, WM_CLOSE, 0, 0) != FALSE;
}

bool SetWindowSize(HWND hwnd, int width, int height)
{
    if (hwnd == nullptr)
        return false;
    return SetWindowPos(hwnd, nullptr, 0, 0, width, height,
                        SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE) != FALSE;
}

bool SetWindowVisible(HWND hwnd, bool visible)
{
    if (hwnd == nullptr)
        return false;
    return ShowWindow(hwnd, visible ? SW_SHOW : SW_HIDE) != FALSE;
}

bool IsWindowVisibleEx(HWND hwnd)
{
    if (hwnd == nullptr)
        return false;
    return IsWindowVisible(hwnd) != FALSE;
}

// ---------------------------------------------------------------------------
//  文件
// ---------------------------------------------------------------------------
bool ReadFileBytes(const std::wstring& path, std::vector<std::uint8_t>& out)
{
    out.clear();
    if (path.empty())
        return false;

    HANDLE hFile = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ,
                               nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (hFile == INVALID_HANDLE_VALUE)
        return false;

    bool ok = false;
    LARGE_INTEGER size = {};
    if (GetFileSizeEx(hFile, &size) && size.QuadPart >= 0)
    {
        std::vector<std::uint8_t> buf(static_cast<size_t>(size.QuadPart));
        size_t offset = 0;
        ok = true;

        // 分块读，单次不超过 1GB（ReadFile 的长度参数是 DWORD）
        while (offset < buf.size())
        {
            const DWORD toRead = static_cast<DWORD>(
                std::min<size_t>(buf.size() - offset, 0x40000000));
            DWORD read = 0;
            if (!ReadFile(hFile, buf.data() + offset, toRead, &read, nullptr) || read == 0)
            {
                ok = false;
                break;
            }
            offset += read;
        }

        if (ok)
            out.swap(buf);
    }

    CloseHandle(hFile);
    return ok;
}

bool WriteFileBytes(const std::wstring& path, const char* data, int len)
{
    if (path.empty() || data == nullptr || len < 0)
        return false;

    HANDLE hFile = CreateFileW(path.c_str(), GENERIC_WRITE, 0,
                               nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (hFile == INVALID_HANDLE_VALUE)
        return false;

    bool ok = true;
    size_t offset = 0;
    const size_t total = static_cast<size_t>(len);

    // 分块写，单次不超过 1GB（WriteFile 的长度参数是 DWORD）
    while (offset < total)
    {
        const DWORD toWrite = static_cast<DWORD>(
            std::min<size_t>(total - offset, 0x40000000));
        DWORD written = 0;
        if (!WriteFile(hFile, data + offset, toWrite, &written, nullptr) || written == 0)
        {
            ok = false;
            break;
        }
        offset += written;
    }

    CloseHandle(hFile);
    return ok;
}

// 窄版本：把 UTF-8 路径解码成 UTF-16 后转调宽版本，逻辑只有一份
bool ReadFileBytes(const std::string& path, std::vector<std::uint8_t>& out)
{
    return ReadFileBytes(Utf8ToUtf16(path), out);
}

bool WriteFileBytes(const std::string& path, const char* data, int len)
{
    return WriteFileBytes(Utf8ToUtf16(path), data, len);
}

std::wstring GetRunDirectoryW()
{
    wchar_t buf[32768] = {};
    const DWORD len = GetModuleFileNameW(nullptr, buf, static_cast<DWORD>(_countof(buf)));
    if (len == 0 || len >= _countof(buf))
        return std::wstring();

    std::wstring dir(buf, static_cast<size_t>(len));
    const size_t pos = dir.find_last_of(L'\\');
    if (pos == std::wstring::npos)
        return std::wstring();

    dir.resize(pos + 1); // 保留结尾反斜杠
    return dir;
}

std::string GetRunDirectory()
{
    return Utf16ToUtf8(GetRunDirectoryW());
}

// ---------------------------------------------------------------------------
//  特定目录
// ---------------------------------------------------------------------------
std::wstring GetWorkDirectoryW()
{
    DWORD required = ::GetCurrentDirectoryW(0, nullptr);
    if (required == 0)
        return std::wstring();

    std::wstring buf(static_cast<size_t>(required), L'\0');
    const DWORD len = ::GetCurrentDirectoryW(required, &buf[0]);
    if (len == 0 || len >= required)
        return std::wstring();

    buf.resize(static_cast<size_t>(len));
    return EnsureTrailingBackslashW(std::move(buf));
}

std::string GetWorkDirectory()
{
    return Utf16ToUtf8(GetWorkDirectoryW());
}

std::wstring GetWinDirectoryW()
{
    UINT required = ::GetWindowsDirectoryW(nullptr, 0);
    if (required == 0)
        return std::wstring();

    std::wstring buf(static_cast<size_t>(required), L'\0');
    const UINT len = ::GetWindowsDirectoryW(&buf[0], required);
    if (len == 0 || len >= required)
        return std::wstring();

    buf.resize(static_cast<size_t>(len));
    return EnsureTrailingBackslashW(std::move(buf));
}

std::string GetWinDirectory()
{
    return Utf16ToUtf8(GetWinDirectoryW());
}

std::wstring GetSysDirectoryW()
{
    UINT required = ::GetSystemDirectoryW(nullptr, 0);
    if (required == 0)
        return std::wstring();

    std::wstring buf(static_cast<size_t>(required), L'\0');
    const UINT len = ::GetSystemDirectoryW(&buf[0], required);
    if (len == 0 || len >= required)
        return std::wstring();

    buf.resize(static_cast<size_t>(len));
    return EnsureTrailingBackslashW(std::move(buf));
}

std::string GetSysDirectory()
{
    return Utf16ToUtf8(GetSysDirectoryW());
}

std::wstring GetTempDirectoryW()
{
    DWORD required = ::GetTempPathW(0, nullptr);
    if (required == 0)
        return std::wstring();

    std::wstring buf(static_cast<size_t>(required), L'\0');
    const DWORD len = ::GetTempPathW(required, &buf[0]);
    if (len == 0 || len >= required)
        return std::wstring();

    buf.resize(static_cast<size_t>(len));
    return EnsureTrailingBackslashW(std::move(buf));
}

std::string GetTempDirectory()
{
    return Utf16ToUtf8(GetTempDirectoryW());
}

std::wstring GetDesktopDirectoryW()
{
    return GetKnownFolderDirectoryW(FOLDERID_Desktop);
}

std::string GetDesktopDirectory()
{
    return Utf16ToUtf8(GetDesktopDirectoryW());
}

std::wstring GetDocumentsDirectoryW()
{
    return GetKnownFolderDirectoryW(FOLDERID_Documents);
}

std::string GetDocumentsDirectory()
{
    return Utf16ToUtf8(GetDocumentsDirectoryW());
}

std::wstring GetDownloadsDirectoryW()
{
    return GetKnownFolderDirectoryW(FOLDERID_Downloads);
}

std::string GetDownloadsDirectory()
{
    return Utf16ToUtf8(GetDownloadsDirectoryW());
}

std::wstring GetUserDirectoryW()
{
    return GetKnownFolderDirectoryW(FOLDERID_Profile);
}

std::string GetUserDirectory()
{
    return Utf16ToUtf8(GetUserDirectoryW());
}

std::wstring GetAppDataDirectoryW()
{
    return GetKnownFolderDirectoryW(FOLDERID_RoamingAppData);
}

std::string GetAppDataDirectory()
{
    return Utf16ToUtf8(GetAppDataDirectoryW());
}

std::wstring GetLocalAppDataDirectoryW()
{
    return GetKnownFolderDirectoryW(FOLDERID_LocalAppData);
}

std::string GetLocalAppDataDirectory()
{
    return Utf16ToUtf8(GetLocalAppDataDirectoryW());
}

std::wstring GetProgramDataDirectoryW()
{
    return GetKnownFolderDirectoryW(FOLDERID_ProgramData);
}

std::string GetProgramDataDirectory()
{
    return Utf16ToUtf8(GetProgramDataDirectoryW());
}

std::wstring GetProgramFilesDirectoryW()
{
    return GetKnownFolderDirectoryW(FOLDERID_ProgramFiles);
}

std::string GetProgramFilesDirectory()
{
    return Utf16ToUtf8(GetProgramFilesDirectoryW());
}

std::wstring GetProgramFilesX86DirectoryW()
{
    return GetKnownFolderDirectoryW(FOLDERID_ProgramFilesX86);
}

std::string GetProgramFilesX86Directory()
{
    return Utf16ToUtf8(GetProgramFilesX86DirectoryW());
}

std::wstring GetStartupDirectoryW()
{
    return GetKnownFolderDirectoryW(FOLDERID_Startup);
}

std::string GetStartupDirectory()
{
    return Utf16ToUtf8(GetStartupDirectoryW());
}

} // namespace utils
