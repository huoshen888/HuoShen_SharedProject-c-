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

struct WildcardCheck {
    std::size_t offset = 0;
    unsigned char value = 0;
    unsigned char mask = 0;
};

struct CompiledPattern {
    std::size_t length = 0;
    std::size_t anchorOffset = kInvalidIndex;
    unsigned char anchorByte = 0;
    std::vector<WildcardCheck> checks;
};

bool IsAsciiSpace(char ch)
{
    return ch == ' ' || ch == '\t' || ch == '\r' || ch == '\n';
}

bool ParseHexNibble(char ch, unsigned char& value, unsigned char& mask)
{
    if (ch >= '0' && ch <= '9') {
        value = static_cast<unsigned char>(ch - '0');
        mask = 0x0Fu;
        return true;
    }
    if (ch >= 'a' && ch <= 'f') {
        value = static_cast<unsigned char>(ch - 'a' + 10);
        mask = 0x0Fu;
        return true;
    }
    if (ch >= 'A' && ch <= 'F') {
        value = static_cast<unsigned char>(ch - 'A' + 10);
        mask = 0x0Fu;
        return true;
    }
    if (ch == '?' || ch == '*') {
        value = 0;
        mask = 0;
        return true;
    }
    return false;
}

bool ParseBytePair(char hiCh, char loCh, unsigned char& value, unsigned char& mask)
{
    unsigned char hiVal = 0;
    unsigned char hiMask = 0;
    unsigned char loVal = 0;
    unsigned char loMask = 0;
    if (!ParseHexNibble(hiCh, hiVal, hiMask) || !ParseHexNibble(loCh, loVal, loMask)) {
        return false;
    }
    value = static_cast<unsigned char>((hiVal << 4) | loVal);
    mask = static_cast<unsigned char>((hiMask << 4) | loMask);
    return true;
}

bool ParseWildcardPattern(std::string_view pattern, CompiledPattern& out)
{
    out = CompiledPattern{};

    std::vector<unsigned char> values;
    std::vector<unsigned char> masks;

    std::size_t i = 0;
    while (i < pattern.size()) {
        while (i < pattern.size() && IsAsciiSpace(pattern[i])) {
            ++i;
        }
        if (i >= pattern.size()) {
            break;
        }

        const std::size_t tokenStart = i;
        while (i < pattern.size() && !IsAsciiSpace(pattern[i])) {
            ++i;
        }
        const std::string_view token = pattern.substr(tokenStart, i - tokenStart);

        if (token.size() == 1) {
            if (token[0] == '?' || token[0] == '*') {
                values.push_back(0);
                masks.push_back(0);
                continue;
            }
            return false;
        }

        if (token[0] == '0' && (token[1] == 'x' || token[1] == 'X')) {
            if (token.size() != 4) {
                return false;
            }
            unsigned char value = 0;
            unsigned char mask = 0;
            if (!ParseBytePair(token[2], token[3], value, mask)) {
                return false;
            }
            values.push_back(value);
            masks.push_back(mask);
            continue;
        }

        if ((token.size() % 2) != 0) {
            return false;
        }

        for (std::size_t j = 0; j < token.size(); j += 2) {
            unsigned char value = 0;
            unsigned char mask = 0;
            if (!ParseBytePair(token[j], token[j + 1], value, mask)) {
                return false;
            }
            values.push_back(value);
            masks.push_back(mask);
        }
    }

    if (values.empty()) {
        return false;
    }

    out.length = values.size();
    for (std::size_t idx = 0; idx < values.size(); ++idx) {
        if (out.anchorOffset == kInvalidIndex && masks[idx] == 0xFFu) {
            out.anchorOffset = idx;
            out.anchorByte = values[idx];
        } else if (masks[idx] != 0) {
            out.checks.push_back(WildcardCheck{idx, values[idx], masks[idx]});
        }
    }

    return true;
}

bool MatchesChecks(const unsigned char* p, const std::vector<WildcardCheck>& checks)
{
    for (const WildcardCheck& c : checks) {
        if ((p[c.offset] & c.mask) != c.value) {
            return false;
        }
    }
    return true;
}

std::size_t FindWildcardCompiled(const unsigned char* data, std::size_t size,
                                 const CompiledPattern& compiled, std::size_t start)
{
    if (data == nullptr || size == 0 || compiled.length == 0 || compiled.length > size) {
        return kInvalidIndex;
    }
    if (start >= size || start > size - compiled.length) {
        return kInvalidIndex;
    }

    const unsigned char* cur = data + start;
    const unsigned char* const last = data + size - compiled.length;

    if (compiled.anchorOffset != kInvalidIndex) {
        for (;;) {
            if (cur > last) {
                return kInvalidIndex;
            }

            const std::size_t remaining = static_cast<std::size_t>(last - cur) + 1;
            const void* hit =
                std::memchr(cur + compiled.anchorOffset, compiled.anchorByte, remaining);
            if (hit == nullptr) {
                return kInvalidIndex;
            }

            const unsigned char* p = static_cast<const unsigned char*>(hit) - compiled.anchorOffset;
            if (MatchesChecks(p, compiled.checks)) {
                return static_cast<std::size_t>(p - data);
            }

            cur = p + 1;
        }
    }

    if (compiled.checks.empty()) {
        return start;
    }

    for (const unsigned char* p = cur; p <= last; ++p) {
        if (MatchesChecks(p, compiled.checks)) {
            return static_cast<std::size_t>(p - data);
        }
    }
    return kInvalidIndex;
}

std::vector<std::size_t> FindWildcardAllCore(const unsigned char* data, std::size_t size,
                                             std::string_view pattern, std::size_t start)
{
    std::vector<std::size_t> hits;
    if (data == nullptr || size == 0) {
        return hits;
    }

    CompiledPattern compiled;
    if (!ParseWildcardPattern(pattern, compiled)) {
        return hits;
    }
    if (compiled.length > size || start >= size || start > size - compiled.length) {
        return hits;
    }

    const std::size_t lastStart = size - compiled.length;
    std::size_t cursor = start;
    for (;;) {
        const std::size_t hit = FindWildcardCompiled(data, size, compiled, cursor);
        if (hit == kInvalidIndex) {
            break;
        }
        hits.push_back(hit);
        if (hit >= lastStart) {
            break;
        }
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

// ---------------------------------------------------------------------------
//  通配符特征码版
// ---------------------------------------------------------------------------
std::size_t FindPatternWildcard(const void* data, std::size_t size, std::string_view pattern,
                                std::size_t start)
{
    CompiledPattern compiled;
    if (!ParseWildcardPattern(pattern, compiled)) {
        return kInvalidIndex;
    }
    return FindWildcardCompiled(static_cast<const unsigned char*>(data), size, compiled, start);
}

std::vector<std::size_t> FindPatternWildcardAll(const void* data, std::size_t size,
                                                std::string_view pattern, std::size_t start)
{
    return FindWildcardAllCore(static_cast<const unsigned char*>(data), size, pattern, start);
}

std::size_t FindPatternWildcard(std::string_view data, std::string_view pattern,
                                std::size_t start)
{
    return FindPatternWildcard(data.data(), data.size(), pattern, start);
}

std::vector<std::size_t> FindPatternWildcardAll(std::string_view data, std::string_view pattern,
                                                std::size_t start)
{
    return FindPatternWildcardAll(data.data(), data.size(), pattern, start);
}

std::size_t FindPatternWildcard(const std::vector<std::uint8_t>& data, std::string_view pattern,
                                std::size_t start)
{
    return FindPatternWildcard(data.data(), data.size(), pattern, start);
}

std::vector<std::size_t> FindPatternWildcardAll(const std::vector<std::uint8_t>& data,
                                                std::string_view pattern, std::size_t start)
{
    return FindPatternWildcardAll(data.data(), data.size(), pattern, start);
}

} // namespace utils
