#pragma once
// ============================================================================
//  PatternScan.h —— 特征码（字节序列 / 通配符）搜索（只用标准库）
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

// ---------------------------------------------------------------------------
//  通配符特征码版（IDA / 十六进制文本格式）
//
//  格式说明：
//    * 支持空白分隔的十六进制字节（大小写不敏感），如 "48 8B ?? ?? 89"
//    * 全字节通配符：支持 "??"、"?"、"**"、"*"
//    * 半字节通配符：支持高/低半字节通配，如 "4?"、"?8"
//    * 可选 "0x"/"0X" 单字节前缀（如 "0x48 0x8B ??"）及无空格紧凑写法（如 "488B??89"）
//    * 格式非法或为空时视为未找到（返回 kInvalidIndex 或空数组）
// ---------------------------------------------------------------------------

std::size_t FindPatternWildcard(const void* data, std::size_t size, std::string_view pattern,
                                std::size_t start = 0);
std::vector<std::size_t> FindPatternWildcardAll(const void* data, std::size_t size,
                                                std::string_view pattern,
                                                std::size_t start = 0);

std::size_t FindPatternWildcard(std::string_view data, std::string_view pattern,
                                std::size_t start = 0);
std::vector<std::size_t> FindPatternWildcardAll(std::string_view data, std::string_view pattern,
                                                std::size_t start = 0);

std::size_t FindPatternWildcard(const std::vector<std::uint8_t>& data, std::string_view pattern,
                                std::size_t start = 0);
std::vector<std::size_t> FindPatternWildcardAll(const std::vector<std::uint8_t>& data,
                                                std::string_view pattern,
                                                std::size_t start = 0);

} // namespace utils
