#pragma once
// ============================================================================
//  FilePath.h —— 路径与目录操作（仅依赖 Windows SDK）
//
//  约定：
//    * 路径参数一律按 UTF-8 解释，返回值也是 UTF-8
//    * 返回 bool 的函数：true = 成功，false = 失败
//    * 目录遍历用回调式，回调返回 false 表示提前中断
// ============================================================================
#include <functional>
#include <string>

namespace utils {

// ---------------------------- 查询 ----------------------------

// 路径是否存在（文件或目录都算）。
bool PathExists(const std::string& path);

// 是否是已存在的文件（目录返回 false）。
bool FileExists(const std::string& path);

// 是否是已存在的目录。
bool DirectoryExists(const std::string& path);

// ---------------------------- 增删改 ----------------------------

// 递归创建目录，父目录不存在会一并创建；目录已存在视为成功。
bool CreateDirectoryRecursive(const std::string& path);

// 删除文件（会先清掉只读属性）。文件不存在返回 false。
bool DeleteFileEx(const std::string& path);

// 删除目录。recursive = false 时目录必须为空，否则失败。
// 递归删除时不跟随 junctions / 符号链接（链接本身作为目录删除）。
bool DeleteDirectory(const std::string& path, bool recursive = false);

// 复制文件。overwrite = false 且目标已存在时返回 false。
bool CopyFileTo(const std::string& from, const std::string& to, bool overwrite = true);

// 移动/重命名文件或目录。跨盘移动时自动退化为「复制 + 删除源文件」。
bool MoveFileTo(const std::string& from, const std::string& to);

// ---------------------------- 遍历 ----------------------------

// 目录遍历回调：
//   fullPath    完整路径（UTF-8）
//   name        仅名字部分（UTF-8）
//   isDirectory 是否目录
// 回调返回 false 即中止遍历。
using DirectoryVisitor = std::function<bool(const std::string& fullPath, const std::string& name, bool isDirectory)>;

// 遍历目录（不含 "." 与 ".."）。
// recursive = true 时递归子目录，但不进入 junctions / 符号链接（避免循环与越界）。
// 返回值：true = 完整遍历结束；false = 回调中断或目录无法打开。
bool EnumDirectory(const std::string& directory, bool recursive, const DirectoryVisitor& visitor);

// ---------------------------- 拆分与拼接 ----------------------------

// 取文件名（含扩展名），如 "C:\\a\\b.txt" → "b.txt"。
std::string GetFileName(const std::string& path);

// 取文件名主干（不含扩展名），如 "C:\\a\\b.txt" → "b"。
std::string GetFileStem(const std::string& path);

// 取扩展名，带点返回：如 "C:\\a\\b.txt" → ".txt"。
// 无扩展名返回空串；多段后缀只取最后一段（"a.tar.gz" → ".gz"）；
// 以点开头的隐藏文件名（如 ".gitignore"）视为无扩展名。
std::string GetExtension(const std::string& path);

// 取父目录，不带结尾分隔符：如 "C:\\a\\b.txt" → "C:\\a"，"C:\\a" → "C:\\"。
// 已经是根（"C:\\"）返回自身；没有分隔符的纯文件名返回空串。
std::string GetParentDirectory(const std::string& path);

// 拼接两段路径：自动补齐/去除多余的分隔符；right 是绝对路径时直接返回 right。
std::string CombinePath(const std::string& left, const std::string& right);

// 规范化路径（GetFullPathName）：转成绝对路径，并解析 "." 与 ".."。
// 边界：不做长路径前缀处理，超过 MAX_PATH 的路径请自行加 "\\\\?\\" 前缀后再传入。
std::string NormalizePath(const std::string& path);

// 创建并返回一个立即可用的临时文件完整路径（UTF-8，默认后缀 ".tmp"），失败返回空串。
std::string GetTempFilePath(const std::string& extension = ".tmp");

// ===========================================================================
//  宽字符版本
//
//  * 路径参数按 UTF-16 传入，返回值同样是 UTF-16
//  * 语义、失败条件、副作用与上面的窄版本完全一致（共用同一套实现）
//  * 窄版本内部把 UTF-8 解码成 UTF-16 后转调这里，逻辑只有一份
// ===========================================================================

bool PathExists(const std::wstring& path);
bool FileExists(const std::wstring& path);
bool DirectoryExists(const std::wstring& path);

bool CreateDirectoryRecursive(const std::wstring& path);
bool DeleteFileEx(const std::wstring& path);
bool DeleteDirectory(const std::wstring& path, bool recursive = false);
bool CopyFileTo(const std::wstring& from, const std::wstring& to, bool overwrite = true);
bool MoveFileTo(const std::wstring& from, const std::wstring& to);

// 宽字符版遍历回调（参数是完整路径与名字，均 UTF-16）
using WideDirectoryVisitor =
    std::function<bool(const std::wstring& fullPath, const std::wstring& name, bool isDirectory)>;

bool EnumDirectory(const std::wstring& directory, bool recursive, const WideDirectoryVisitor& visitor);

std::wstring GetFileName(const std::wstring& path);
std::wstring GetFileStem(const std::wstring& path);
std::wstring GetExtension(const std::wstring& path);
std::wstring GetParentDirectory(const std::wstring& path);
std::wstring CombinePath(const std::wstring& left, const std::wstring& right);
std::wstring NormalizePath(const std::wstring& path);

// 宽字符版本（UTF-16，默认后缀 L".tmp"）；因返回类型不同使用 W 后缀，失败返回空串。
std::wstring GetTempFilePathW(const std::wstring& extension = L".tmp");

} // namespace utils
