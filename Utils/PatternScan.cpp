#include "PatternScan.h"

#include <cstring>

namespace utils {

namespace {

// 真正的搜索实现：只依赖 memchr / memcmp
std::size_t FindPatternCore(const unsigned char* data, std::size_t size,
                            const unsigned char* pattern, std::size_t patternLen,
                            std::size_t start)
{
    // 空指针 / 长度为 0 一律视为未找到
    if (data == nullptr || pattern == nullptr) {
        return kInvalidIndex;
    }
    if (size == 0 || patternLen == 0 || patternLen > size) {
        return kInvalidIndex;
    }
    // start == size 也算越界（那里已经没有字节可读了）
    if (start >= size) {
        return kInvalidIndex;
    }
    // 从 start 起剩余长度不够放一个完整特征码
    if (start > size - patternLen) {
        return kInvalidIndex;
    }

    const unsigned char* cur = data + start;
    const unsigned char* const last = data + size - patternLen; // 最后一个合法起点
    const unsigned char first = pattern[0];

    for (;;) {
        if (cur > last) {
            return kInvalidIndex;
        }

        const std::size_t remaining = static_cast<std::size_t>(last - cur) + 1;
        const void* hit = std::memchr(cur, first, remaining);
        if (hit == nullptr) {
            return kInvalidIndex;
        }

        const unsigned char* p = static_cast<const unsigned char*>(hit);
        if (std::memcmp(p, pattern, patternLen) == 0) {
            return static_cast<std::size_t>(p - data);
        }

        // 首字节相同但整体不匹配，从下一个字节继续找候选
        cur = p + 1;
    }
}

// 批量实现：复用单次搜索逐段推进，命中后从 index + 1 继续
std::vector<std::size_t> FindPatternAllCore(const unsigned char* data, std::size_t size,
                                            const unsigned char* pattern, std::size_t patternLen,
                                            std::size_t start)
{
    std::vector<std::size_t> hits;
    if (data == nullptr || pattern == nullptr || size == 0 || patternLen == 0) {
        return hits;
    }

    std::size_t cursor = start;
    for (;;) {
        const std::size_t hit = FindPatternCore(data, size, pattern, patternLen, cursor);
        if (hit == kInvalidIndex) {
            break;
        }
        hits.push_back(hit);
        cursor = hit + 1; // 允许重叠命中，所以只前进一个字节
    }
    return hits;
}

} // anonymous namespace

// ---------------------------------------------------------------------------
//  基础版
// ---------------------------------------------------------------------------
std::size_t FindPattern(const char* data, std::size_t size, const char* pattern,
                        std::size_t patternLen, std::size_t start)
{
    return FindPatternCore(reinterpret_cast<const unsigned char*>(data), size,
                           reinterpret_cast<const unsigned char*>(pattern), patternLen, start);
}

std::vector<std::size_t> FindPatternAll(const char* data, std::size_t size, const char* pattern,
                                        std::size_t patternLen, std::size_t start)
{
    return FindPatternAllCore(reinterpret_cast<const unsigned char*>(data), size,
                              reinterpret_cast<const unsigned char*>(pattern), patternLen, start);
}

// ---------------------------------------------------------------------------
//  便捷重载
// ---------------------------------------------------------------------------
std::size_t FindPattern(std::string_view data, std::string_view pattern, std::size_t start)
{
    return FindPattern(data.data(), data.size(), pattern.data(), pattern.size(), start);
}

std::vector<std::size_t> FindPatternAll(std::string_view data, std::string_view pattern,
                                        std::size_t start)
{
    return FindPatternAll(data.data(), data.size(), pattern.data(), pattern.size(), start);
}

std::size_t FindPattern(const std::vector<std::uint8_t>& data,
                        const std::vector<std::uint8_t>& pattern, std::size_t start)
{
    return FindPattern(reinterpret_cast<const char*>(data.data()), data.size(),
                       reinterpret_cast<const char*>(pattern.data()), pattern.size(), start);
}

std::vector<std::size_t> FindPatternAll(const std::vector<std::uint8_t>& data,
                                        const std::vector<std::uint8_t>& pattern,
                                        std::size_t start)
{
    return FindPatternAll(reinterpret_cast<const char*>(data.data()), data.size(),
                          reinterpret_cast<const char*>(pattern.data()), pattern.size(), start);
}

} // namespace utils
