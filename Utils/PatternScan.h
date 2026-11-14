#pragma once
// ============================================================================
//  PatternScan.h —— 特征码（字节序列）搜索（只用标准库）
//
//  口径：
//    * 结果用下标返回；未找到统一返回 kInvalidIndex，不用 -1
//    * 边界情况（空指针 / 长度为 0 / 起始位置越界 / 剩余长度不足）一律返回未找到，
//      绝不越界读
//    * 内部先用 memchr 找首字节候选，再用 memcmp 校验，避免逐字节暴力比较
//    * 批量版允许重叠命中："aaa" 里搜 "aa" 得到 {0, 1}
// ============================================================================
#include <cstddef>
#include <cstdint>
#include <string_view>
#include <vector>

namespace utils {

// 未找到 / 参数非法的统一返回值
inline constexpr std::size_t kInvalidIndex = static_cast<std::size_t>(-1);

// ---------------------------------------------------------------------------
//  基础版（char 指针 + 长度）
// ---------------------------------------------------------------------------

// 从 start 开始找首个命中，返回命中处相对 data 的下标。
//   data == nullptr / pattern == nullptr / size == 0 / patternLen == 0
//   start >= size / start > size - patternLen（剩余长度不够） → kInvalidIndex
std::size_t FindPattern(const char* data, std::size_t size, const char* pattern,
                        std::size_t patternLen, std::size_t start = 0);

// 从 start 扫到尾部，返回全部命中下标（升序）。
// 参数非法时返回空数组；命中后从 index + 1 继续，所以重叠命中也算。
std::vector<std::size_t> FindPatternAll(const char* data, std::size_t size, const char* pattern,
                                        std::size_t patternLen, std::size_t start = 0);

// ---------------------------------------------------------------------------
//  便捷重载（行为与基础版完全一致）
// ---------------------------------------------------------------------------

std::size_t FindPattern(std::string_view data, std::string_view pattern, std::size_t start = 0);
std::vector<std::size_t> FindPatternAll(std::string_view data, std::string_view pattern,
                                        std::size_t start = 0);

std::size_t FindPattern(const std::vector<std::uint8_t>& data,
                        const std::vector<std::uint8_t>& pattern, std::size_t start = 0);
std::vector<std::size_t> FindPatternAll(const std::vector<std::uint8_t>& data,
                                        const std::vector<std::uint8_t>& pattern,
                                        std::size_t start = 0);

} // namespace utils
