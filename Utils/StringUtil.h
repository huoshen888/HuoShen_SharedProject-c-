#pragma once
// ============================================================================
//  StringUtil.h —— 字符串增强（只用标准库，不依赖 Windows API）
//
//  约定：
//    * 全部按字节处理，不改变原始编码；涉及「字符」的函数只针对 UTF-8
//    * 返回 std::string 的函数：失败或输入非法时返回空串 / 原串（注释里写明）
//    * 分隔符是 std::string，可以是一个字符，也可以是任意长度的串
// ============================================================================
#include <cstddef>
#include <string>
#include <vector>

namespace utils {

// ---------------------------------------------------------------------------
//  拆分 / 合并
// ---------------------------------------------------------------------------

// 按 delimiter 拆分。
//   * delimiter 为空：整个 text 作为唯一元素（text 为空则返回空数组）
//   * text 为空：返回空数组
//   * keepEmpty = false 时丢弃空段（"a,,b" 拆成 {"a","b"}），true 时保留
std::vector<std::string> Split(const std::string& text, const std::string& delimiter,
                               bool keepEmpty = false);

// 用 delimiter 把 parts 连成一个串；parts 为空返回空串。
std::string Join(const std::vector<std::string>& parts, const std::string& delimiter);

// ---------------------------------------------------------------------------
//  修剪
//  chars 指定要去掉的字符集合，默认空格 / 制表符 / 回车 / 换行。
// ---------------------------------------------------------------------------

std::string TrimLeft(const std::string& text, const std::string& chars = " \t\r\n");
std::string TrimRight(const std::string& text, const std::string& chars = " \t\r\n");
std::string Trim(const std::string& text, const std::string& chars = " \t\r\n");

// ---------------------------------------------------------------------------
//  替换
// ---------------------------------------------------------------------------

// 把 text 中所有 from 换成 to。
// from 为空时不做替换，原样返回（避免死循环）。
std::string ReplaceAll(const std::string& text, const std::string& from, const std::string& to);

// ---------------------------------------------------------------------------
//  前后缀判断
// ---------------------------------------------------------------------------

bool StartsWith(const std::string& text, const std::string& prefix);        // 区分大小写
bool EndsWith(const std::string& text, const std::string& suffix);
bool StartsWithNoCase(const std::string& text, const std::string& prefix);  // 只看 ASCII 字母
bool EndsWithNoCase(const std::string& text, const std::string& suffix);

// ---------------------------------------------------------------------------
//  提取
// ---------------------------------------------------------------------------

// 取 front 与 after 之间的子串（结果不含 front；after 从 front 之后开始找）。
//   * 找不到 front：返回空串
//   * front 之后找不到 after：返回空串
//   * after 为空：返回空串（空串在起始位置即可命中，区间长度为 0）
std::string SubstrBetween(const std::string& text, const std::string& front,
                          const std::string& after);

// ---------------------------------------------------------------------------
//  大小写（只转换 ASCII 的 A-Z / a-z，不会破坏 UTF-8 多字节序列）
// ---------------------------------------------------------------------------

std::string ToLowerAscii(const std::string& text);
std::string ToUpperAscii(const std::string& text);

// ---------------------------------------------------------------------------
//  UTF-8 字符计数与按字符截取
//
//  非法字节策略（与 Utf8Substr 保持一致）：
//    * 一个字节能以合法 UTF-8 前缀开头、且后续续字节齐全，才算一个字符
//    * 其余任何非法字节（孤立续字节、被截断的多字节序列、0xF8 以上）
//      各自单独算 1 个字符，并且不会被吞掉后面的字节
//    * 只做前缀 / 续字节校验，不校验超范围码点与非最短编码
// ---------------------------------------------------------------------------

// 字符个数（不是字节数）；ASCII 时等于 size()。
std::size_t Utf8Length(const std::string& text);

// 按「字符」下标截取，返回原始字节片段（不做任何重新编码，不丢数据）。
//   * startCodepoint 从 0 开始，越界返回空串
//   * count = kUtf8ToEnd 表示截到串尾
//   * 非法字节按上述策略各占 1 个字符计数，返回时原样搬过去
inline constexpr std::size_t kUtf8ToEnd = static_cast<std::size_t>(-1);
std::string Utf8Substr(const std::string& text, std::size_t startCodepoint,
                       std::size_t count = kUtf8ToEnd);

} // namespace utils
