#include "FilePath.h"
#include "utils.h"

#include <cstdint>
#include <random>

namespace {

// 宽窄两版共用的字符工具
const char* Separators(char) { return "\\/"; }
const wchar_t* Separators(wchar_t) { return L"\\/"; }

template <typename CharT>
bool IsSeparator(CharT c)
{
    return c == static_cast<CharT>('\\') || c == static_cast<CharT>('/');
}

// 目录 + 名字拼成完整路径（内部用宽字符，避免 UTF-8 多字节干扰）
std::wstring JoinW(const std::wstring& dir, const wchar_t* name)
{
    std::wstring full = dir;
    if (!full.empty() && !IsSeparator(full.back())) {
        full += L'\\';
    }
    full += name;
    return full;
}

// 递归遍历实现：不进入重解析点（junction / 符号链接）
bool EnumDirectoryImpl(const std::wstring& dir, bool recursive,
                       const utils::WideDirectoryVisitor& visitor)
{
    std::wstring pattern = dir;
    if (pattern.empty() || !IsSeparator(pattern.back())) {
        pattern += L'\\';
    }
    pattern += L'*';

    WIN32_FIND_DATAW fd{};
    HANDLE handle = ::FindFirstFileW(pattern.c_str(), &fd);
    if (handle == INVALID_HANDLE_VALUE) {
        return false;
    }

    bool completed = true;
    do {
        // 跳过 "." 与 ".."
        if (fd.cFileName[0] == L'.' &&
            (fd.cFileName[1] == L'\0' || (fd.cFileName[1] == L'.' && fd.cFileName[2] == L'\0'))) {
            continue;
        }

        const bool isDirectory = (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
        const std::wstring full = JoinW(dir, fd.cFileName);

        if (!visitor(full, fd.cFileName, isDirectory)) {
            completed = false;
            break;
        }

        if (recursive && isDirectory && (fd.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) == 0) {
            if (!EnumDirectoryImpl(full, recursive, visitor)) {
                completed = false;
                break;
            }
        }
    } while (::FindNextFileW(handle, &fd) != FALSE);

    (void)::FindClose(handle);
    return completed;
}

// 递归删除：子项先删，再删空目录；链接本身按目录删除，不跟进去
bool RemoveDirectoryRecursiveW(const std::wstring& dir)
{
    std::wstring pattern = dir;
    if (pattern.empty() || !IsSeparator(pattern.back())) {
        pattern += L'\\';
    }
    pattern += L'*';

    WIN32_FIND_DATAW fd{};
    HANDLE handle = ::FindFirstFileW(pattern.c_str(), &fd);
    if (handle != INVALID_HANDLE_VALUE) {
        bool ok = true;
        do {
            if (fd.cFileName[0] == L'.' &&
                (fd.cFileName[1] == L'\0' || (fd.cFileName[1] == L'.' && fd.cFileName[2] == L'\0'))) {
                continue;
            }

            const std::wstring full = JoinW(dir, fd.cFileName);
            const bool isDirectory = (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
            const bool isLink = (fd.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) != 0;

            if (isDirectory && !isLink) {
                if (!RemoveDirectoryRecursiveW(full)) {
                    ok = false;
                    break;
                }
            } else if (isDirectory) {
                if (::RemoveDirectoryW(full.c_str()) == FALSE) {
                    ok = false;
                    break;
                }
            } else {
                (void)::SetFileAttributesW(full.c_str(), FILE_ATTRIBUTE_NORMAL);
                if (::DeleteFileW(full.c_str()) == FALSE) {
                    ok = false;
                    break;
                }
            }
        } while (::FindNextFileW(handle, &fd) != FALSE);

        (void)::FindClose(handle);
        if (!ok) {
            return false;
        }
    }

    return ::RemoveDirectoryW(dir.c_str()) != FALSE;
}

// ---------------------------------------------------------------------------
//  纯字符串处理：用模板让 char / wchar_t 共用一份逻辑
// ---------------------------------------------------------------------------

template <typename Str>
Str GetFileNameImpl(const Str& path)
{
    using CharT = typename Str::value_type;
    const std::size_t pos = path.find_last_of(Separators(CharT()));
    if (pos == Str::npos) {
        return path;
    }
    return path.substr(pos + 1);
}

template <typename Str>
Str GetExtensionImpl(const Str& path)
{
    using CharT = typename Str::value_type;
    const Str name = GetFileNameImpl(path);
    const std::size_t dot = name.find_last_of(static_cast<CharT>('.'));
    // dot == 0 视为隐藏文件名（如 ".gitignore"），按无扩展名处理
    if (dot == Str::npos || dot == 0) {
        return Str();
    }
    return name.substr(dot);
}

template <typename Str>
Str GetFileStemImpl(const Str& path)
{
    const Str name = GetFileNameImpl(path);
    const Str ext = GetExtensionImpl(path);
    if (ext.empty()) {
        return name;
    }
    return name.substr(0, name.size() - ext.size());
}

template <typename Str>
Str GetParentDirectoryImpl(const Str& path)
{
    using CharT = typename Str::value_type;
    if (path.empty()) {
        return Str();
    }

    Str p = path;
    // 去掉结尾多余的分隔符，但保留 "C:\" 这样的根
    while (p.size() > 1 && IsSeparator(p.back())) {
        if (p.size() == 3 && p[1] == static_cast<CharT>(':')) {
            break;
        }
        p.pop_back();
    }

    const std::size_t pos = p.find_last_of(Separators(CharT()));
    if (pos == Str::npos) {
        return Str();
    }
    if (pos == 0) {
        return p.substr(0, 1);
    }
    // "C:\xxx" 的父目录是 "C:\"
    if (pos == 2 && p.size() > 3 && p[1] == static_cast<CharT>(':')) {
        return p.substr(0, 3);
    }
    return p.substr(0, pos);
}

template <typename Str>
Str CombinePathImpl(const Str& left, const Str& right)
{
    using CharT = typename Str::value_type;
    if (right.empty()) {
        return left;
    }
    // right 是绝对路径：盘符或根分隔符开头，直接采用
    if (right.size() >= 2 && right[1] == static_cast<CharT>(':')) {
        return right;
    }
    if (IsSeparator(right.front())) {
        return right;
    }
    if (left.empty()) {
        return right;
    }
    if (IsSeparator(left.back())) {
        return left + right;
    }
    return left + static_cast<CharT>('\\') + right;
}

} // namespace

namespace utils {

// ===========================================================================
//  查询
// ===========================================================================
bool PathExists(const std::wstring& path)
{
    if (path.empty()) {
        return false;
    }
    return ::GetFileAttributesW(path.c_str()) != INVALID_FILE_ATTRIBUTES;
}

bool PathExists(const std::string& path)
{
    return PathExists(Utf8ToUtf16(path));
}

bool FileExists(const std::wstring& path)
{
    if (path.empty()) {
        return false;
    }
    const DWORD attr = ::GetFileAttributesW(path.c_str());
    return attr != INVALID_FILE_ATTRIBUTES && (attr & FILE_ATTRIBUTE_DIRECTORY) == 0;
}

bool FileExists(const std::string& path)
{
    return FileExists(Utf8ToUtf16(path));
}

bool DirectoryExists(const std::wstring& path)
{
    if (path.empty()) {
        return false;
    }
    const DWORD attr = ::GetFileAttributesW(path.c_str());
    return attr != INVALID_FILE_ATTRIBUTES && (attr & FILE_ATTRIBUTE_DIRECTORY) != 0;
}

bool DirectoryExists(const std::string& path)
{
    return DirectoryExists(Utf8ToUtf16(path));
}

// ===========================================================================
//  增删改
// ===========================================================================
bool CreateDirectoryRecursive(const std::wstring& path)
{
    if (path.empty()) {
        return false;
    }

    const DWORD attr = ::GetFileAttributesW(path.c_str());
    if (attr != INVALID_FILE_ATTRIBUTES) {
        return (attr & FILE_ATTRIBUTE_DIRECTORY) != 0;
    }

    std::wstring current;
    size_t i = 0;

    // UNC 路径（\\server\share\...）的前两段是服务器和共享名，不能创建
    int skipSegments = 0;
    if (path.size() >= 2 && IsSeparator(path[0]) && IsSeparator(path[1])) {
        current = L"\\\\";
        i = 2;
        skipSegments = 2;
    }

    while (i < path.size()) {
        if (IsSeparator(path[i])) {
            ++i;
            continue;
        }

        const size_t start = i;
        while (i < path.size() && !IsSeparator(path[i])) {
            ++i;
        }

        if (!current.empty() && !IsSeparator(current.back())) {
            current += L'\\';
        }
        current.append(path, start, i - start);

        if (skipSegments > 0) {
            --skipSegments;
            continue;
        }
        // 盘符本身（"C:"）不需要创建
        if (current.size() == 2 && current[1] == L':') {
            continue;
        }

        if (::CreateDirectoryW(current.c_str(), nullptr) == FALSE) {
            const DWORD err = ::GetLastError();
            if (err != ERROR_ALREADY_EXISTS) {
                return false;
            }
        }
    }

    return DirectoryExists(path);
}

bool CreateDirectoryRecursive(const std::string& path)
{
    return CreateDirectoryRecursive(Utf8ToUtf16(path));
}

bool DeleteFileEx(const std::wstring& path)
{
    if (path.empty()) {
        return false;
    }
    // 先去掉只读属性，否则 DeleteFile 会失败
    (void)::SetFileAttributesW(path.c_str(), FILE_ATTRIBUTE_NORMAL);
    return ::DeleteFileW(path.c_str()) != FALSE;
}

bool DeleteFileEx(const std::string& path)
{
    return DeleteFileEx(Utf8ToUtf16(path));
}

bool DeleteDirectory(const std::wstring& path, bool recursive)
{
    if (path.empty()) {
        return false;
    }
    if (!recursive) {
        return ::RemoveDirectoryW(path.c_str()) != FALSE;
    }
    return RemoveDirectoryRecursiveW(path);
}

bool DeleteDirectory(const std::string& path, bool recursive)
{
    return DeleteDirectory(Utf8ToUtf16(path), recursive);
}

bool CopyFileTo(const std::wstring& from, const std::wstring& to, bool overwrite)
{
    if (from.empty() || to.empty()) {
        return false;
    }
    return ::CopyFileW(from.c_str(), to.c_str(), overwrite ? FALSE : TRUE) != FALSE;
}

bool CopyFileTo(const std::string& from, const std::string& to, bool overwrite)
{
    return CopyFileTo(Utf8ToUtf16(from), Utf8ToUtf16(to), overwrite);
}

bool MoveFileTo(const std::wstring& from, const std::wstring& to)
{
    if (from.empty() || to.empty()) {
        return false;
    }
    // MOVEFILE_COPY_ALLOWED：跨盘时系统自动改成「复制 + 删除源」
    const DWORD flags = MOVEFILE_COPY_ALLOWED | MOVEFILE_REPLACE_EXISTING;
    return ::MoveFileExW(from.c_str(), to.c_str(), flags) != FALSE;
}

bool MoveFileTo(const std::string& from, const std::string& to)
{
    return MoveFileTo(Utf8ToUtf16(from), Utf8ToUtf16(to));
}

// ===========================================================================
//  遍历
// ===========================================================================
bool EnumDirectory(const std::wstring& directory, bool recursive,
                   const WideDirectoryVisitor& visitor)
{
    if (directory.empty() || !visitor) {
        return false;
    }
    return EnumDirectoryImpl(directory, recursive, visitor);
}

bool EnumDirectory(const std::string& directory, bool recursive, const DirectoryVisitor& visitor)
{
    if (directory.empty() || !visitor) {
        return false;
    }
    // 窄版回调把宽路径转成 UTF-8 后交回给调用方，遍历逻辑仍然只有一份
    const WideDirectoryVisitor wideVisitor =
        [&visitor](const std::wstring& fullPath, const std::wstring& name, bool isDirectory) {
            return visitor(Utf16ToUtf8(fullPath), Utf16ToUtf8(name), isDirectory);
        };
    return EnumDirectory(Utf8ToUtf16(directory), recursive, wideVisitor);
}

// ===========================================================================
//  拆分与拼接（窄版直接转调模板实现，与宽版共用逻辑）
// ===========================================================================
std::wstring GetFileName(const std::wstring& path)
{
    return GetFileNameImpl(path);
}

std::string GetFileName(const std::string& path)
{
    return GetFileNameImpl(path);
}

std::wstring GetFileStem(const std::wstring& path)
{
    return GetFileStemImpl(path);
}

std::string GetFileStem(const std::string& path)
{
    return GetFileStemImpl(path);
}

std::wstring GetExtension(const std::wstring& path)
{
    return GetExtensionImpl(path);
}

std::string GetExtension(const std::string& path)
{
    return GetExtensionImpl(path);
}

std::wstring GetParentDirectory(const std::wstring& path)
{
    return GetParentDirectoryImpl(path);
}

std::string GetParentDirectory(const std::string& path)
{
    return GetParentDirectoryImpl(path);
}

std::wstring CombinePath(const std::wstring& left, const std::wstring& right)
{
    return CombinePathImpl(left, right);
}

std::string CombinePath(const std::string& left, const std::string& right)
{
    return CombinePathImpl(left, right);
}

std::wstring NormalizePath(const std::wstring& path)
{
    if (path.empty()) {
        return std::wstring();
    }

    // 两遍探测：第一遍取所需长度，第二遍真正写入
    const DWORD needed = ::GetFullPathNameW(path.c_str(), 0, nullptr, nullptr);
    if (needed == 0) {
        return std::wstring();
    }

    std::wstring buffer(needed, L'\0');
    const DWORD written = ::GetFullPathNameW(path.c_str(), needed, &buffer[0], nullptr);
    if (written == 0 || written >= needed) {
        return std::wstring();
    }
    buffer.resize(written);
    return buffer;
}

std::string NormalizePath(const std::string& path)
{
    return Utf16ToUtf8(NormalizePath(Utf8ToUtf16(path)));
}

std::wstring GetTempFilePathW(const std::wstring& extension)
{
    wchar_t tempDir[MAX_PATH + 1] = { 0 };
    const DWORD n = ::GetTempPathW(MAX_PATH + 1, tempDir);
    if (n == 0 || n > MAX_PATH) {
        return std::wstring();
    }

    static thread_local std::mt19937 rng(
        std::random_device{}() ^ static_cast<unsigned>(::GetCurrentProcessId())
        ^ static_cast<unsigned>(::GetTickCount64()));

    for (int attempt = 0; attempt < 100; ++attempt) {
        wchar_t name[7] = { 0 };
        std::uint32_t v = rng() & 0xFFFFFFu;
        for (int i = 5; i >= 0; --i) {
            name[i] = L"0123456789abcdef"[v & 0xF];
            v >>= 4;
        }

        std::wstring path = std::wstring(tempDir) + name + extension;
        HANDLE h = ::CreateFileW(path.c_str(), GENERIC_READ | GENERIC_WRITE,
                                 0, nullptr, CREATE_NEW, FILE_ATTRIBUTE_TEMPORARY, nullptr);
        if (h != INVALID_HANDLE_VALUE) {
            ::CloseHandle(h);
            return path;
        }

        const DWORD err = ::GetLastError();
        if (err != ERROR_FILE_EXISTS && err != ERROR_ALREADY_EXISTS) {
            return std::wstring();
        }
    }
    return std::wstring();
}

std::string GetTempFilePath(const std::string& extension)
{
    return Utf16ToUtf8(GetTempFilePathW(Utf8ToUtf16(extension)));
}

} // namespace utils
