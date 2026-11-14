#include "StringUtil.h"

namespace utils {

namespace {

// 从 s[i] 开始的一个「字符」占用多少字节。
// 只有「前缀合法 + 续字节齐全」才算多字节字符，否则按 1 个非法字节处理。
std::size_t Utf8CharSize(const std::string& s, std::size_t i)
{
    const unsigned char lead = static_cast<unsigned char>(s[i]);

    std::size_t continuations = 0;
    if (lead < 0x80) {
        return 1;
    }
    if ((lead & 0xE0) == 0xC0) {
        continuations = 1;
    } else if ((lead & 0xF0) == 0xE0) {
        continuations = 2;
    } else if ((lead & 0xF8) == 0xF0) {
        continuations = 3;
    } else {
        return 1; // 0x80-0xBF 孤立续字节，或 0xF8 以上的非法首字节
    }

    // 后续字节不够，说明序列被截断，首字节自己算一个非法字符
    if (i + continuations >= s.size()) {
        return 1;
    }

    for (std::size_t k = 1; k <= continuations; ++k) {
        const unsigned char c = static_cast<unsigned char>(s[i + k]);
        if ((c & 0xC0) != 0x80) {
            return 1;
        }
    }
    return continuations + 1;
}

// 只看 ASCII 的大小写转换，避免碰到 UTF-8 多字节序列
char LowerAscii(char c)
{
    return (c >= 'A' && c <= 'Z') ? static_cast<char>(c - 'A' + 'a') : c;
}

char UpperAscii(char c)
{
    return (c >= 'a' && c <= 'z') ? static_cast<char>(c - 'a' + 'A') : c;
}

// 不区分大小写的前后缀比较（逐字节按 ASCII 折叠）
bool EqualNoCase(const char* a, const char* b, std::size_t len)
{
    for (std::size_t i = 0; i < len; ++i) {
        if (LowerAscii(a[i]) != LowerAscii(b[i])) {
            return false;
        }
    }
    return true;
}

} // anonymous namespace

// ---------------------------------------------------------------------------
//  拆分 / 合并
// ---------------------------------------------------------------------------
std::vector<std::string> Split(const std::string& text, const std::string& delimiter,
                               bool keepEmpty)
{
    std::vector<std::string> out;
    if (text.empty()) {
        return out;
    }
    // 分隔符为空时无法切分，整体当作一个元素
    if (delimiter.empty()) {
        out.push_back(text);
        return out;
    }

    std::size_t begin = 0;
    for (;;) {
        const std::size_t pos = text.find(delimiter, begin);
        if (pos == std::string::npos) {
            const std::string tail = text.substr(begin);
            if (keepEmpty || !tail.empty()) {
                out.push_back(tail);
            }
            break;
        }

        const std::string part = text.substr(begin, pos - begin);
        if (keepEmpty || !part.empty()) {
            out.push_back(part);
        }
        begin = pos + delimiter.size();
    }
    return out;
}

std::string Join(const std::vector<std::string>& parts, const std::string& delimiter)
{
    if (parts.empty()) {
        return std::string();
    }

    std::size_t total = 0;
    for (const std::string& part : parts) {
        total += part.size();
    }
    if (parts.size() > 1) {
        total += delimiter.size() * (parts.size() - 1);
    }

    std::string out;
    out.reserve(total);
    for (std::size_t i = 0; i < parts.size(); ++i) {
        if (i > 0) {
            out += delimiter;
        }
        out += parts[i];
    }
    return out;
}

// ---------------------------------------------------------------------------
//  修剪
// ---------------------------------------------------------------------------
std::string TrimLeft(const std::string& text, const std::string& chars)
{
    const std::size_t pos = text.find_first_not_of(chars);
    if (pos == std::string::npos) {
        return std::string();
    }
    return text.substr(pos);
}

std::string TrimRight(const std::string& text, const std::string& chars)
{
    const std::size_t pos = text.find_last_not_of(chars);
    if (pos == std::string::npos) {
        return std::string();
    }
    return text.substr(0, pos + 1);
}

std::string Trim(const std::string& text, const std::string& chars)
{
    return TrimLeft(TrimRight(text, chars), chars);
}

// ---------------------------------------------------------------------------
//  替换
// ---------------------------------------------------------------------------
std::string ReplaceAll(const std::string& text, const std::string& from, const std::string& to)
{
    if (from.empty()) {
        return text;
    }

    std::string out;
    out.reserve(text.size());

    std::size_t begin = 0;
    for (;;) {
        const std::size_t pos = text.find(from, begin);
        if (pos == std::string::npos) {
            out.append(text, begin, std::string::npos);
            break;
        }
        out.append(text, begin, pos - begin);
        out += to;
        begin = pos + from.size();
    }
    return out;
}

// ---------------------------------------------------------------------------
//  前后缀判断
// ---------------------------------------------------------------------------
bool StartsWith(const std::string& text, const std::string& prefix)
{
    if (prefix.size() > text.size()) {
        return false;
    }
    return text.compare(0, prefix.size(), prefix) == 0;
}

bool EndsWith(const std::string& text, const std::string& suffix)
{
    if (suffix.size() > text.size()) {
        return false;
    }
    return text.compare(text.size() - suffix.size(), suffix.size(), suffix) == 0;
}

bool StartsWithNoCase(const std::string& text, const std::string& prefix)
{
    if (prefix.size() > text.size()) {
        return false;
    }
    return EqualNoCase(text.data(), prefix.data(), prefix.size());
}

bool EndsWithNoCase(const std::string& text, const std::string& suffix)
{
    if (suffix.size() > text.size()) {
        return false;
    }
    return EqualNoCase(text.data() + (text.size() - suffix.size()), suffix.data(), suffix.size());
}

// ---------------------------------------------------------------------------
//  提取
// ---------------------------------------------------------------------------
std::string SubstrBetween(const std::string& text, const std::string& front,
                          const std::string& after)
{
    const std::size_t start = text.find(front);
    if (start == std::string::npos) {
        return std::string();
    }

    const std::size_t begin = start + front.size();
    const std::size_t end = text.find(after, begin);
    if (end == std::string::npos) {
        return std::string();
    }
    return text.substr(begin, end - begin);
}

// ---------------------------------------------------------------------------
//  大小写
// ---------------------------------------------------------------------------
std::string ToLowerAscii(const std::string& text)
{
    std::string out = text;
    for (char& c : out) {
        c = LowerAscii(c);
    }
    return out;
}

std::string ToUpperAscii(const std::string& text)
{
    std::string out = text;
    for (char& c : out) {
        c = UpperAscii(c);
    }
    return out;
}

// ---------------------------------------------------------------------------
//  UTF-8 字符计数与按字符截取
// ---------------------------------------------------------------------------
std::size_t Utf8Length(const std::string& text)
{
    std::size_t count = 0;
    for (std::size_t i = 0; i < text.size(); i += Utf8CharSize(text, i)) {
        ++count;
    }
    return count;
}

std::string Utf8Substr(const std::string& text, std::size_t startCodepoint, std::size_t count)
{
    if (startCodepoint == kUtf8ToEnd) {
        return std::string();
    }

    // 先按字节推进到第 startCodepoint 个字符的起始位置
    std::size_t i = 0;
    std::size_t skipped = 0;
    while (i < text.size() && skipped < startCodepoint) {
        i += Utf8CharSize(text, i);
        ++skipped;
    }
    if (skipped < startCodepoint) {
        return std::string(); // 起始下标越界
    }

    const std::size_t begin = i;
    std::size_t taken = 0;
    while (i < text.size() && taken < count) {
        i += Utf8CharSize(text, i);
        ++taken;
    }

    // 直接按字节区间取，非法字节原样保留，不丢数据
    return text.substr(begin, i - begin);
}

} // namespace utils
