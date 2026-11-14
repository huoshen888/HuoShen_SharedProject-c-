#include "Codec.h"

#include <windows.h>
#include <bcrypt.h>

#include <algorithm>
#include <array>

// 与 MD5.h 里 #pragma comment(lib, "advapi32.lib") 的做法保持一致
#pragma comment(lib, "bcrypt.lib")

namespace utils {

namespace {

const char kHexLower[] = "0123456789abcdef";
const char kHexUpper[] = "0123456789ABCDEF";
const char kBase64Table[] =
    "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";

// 单个十六进制字符 → 数值，非法返回 -1
int HexValue(char c)
{
    if (c >= '0' && c <= '9') {
        return c - '0';
    }
    if (c >= 'a' && c <= 'f') {
        return c - 'a' + 10;
    }
    if (c >= 'A' && c <= 'F') {
        return c - 'A' + 10;
    }
    return -1;
}

// 单个 Base64 字符 → 六位数值，非法返回 -1
int Base64Value(char c)
{
    if (c >= 'A' && c <= 'Z') {
        return c - 'A';
    }
    if (c >= 'a' && c <= 'z') {
        return c - 'a' + 26;
    }
    if (c >= '0' && c <= '9') {
        return c - '0' + 52;
    }
    if (c == '+') {
        return 62;
    }
    if (c == '/') {
        return 63;
    }
    return -1;
}

bool IsWhite(char c)
{
    return c == ' ' || c == '\t' || c == '\r' || c == '\n' || c == '\v' || c == '\f';
}

std::string ToHexLower(const unsigned char* data, std::size_t len)
{
    std::string out;
    out.resize(len * 2);
    for (std::size_t i = 0; i < len; ++i) {
        out[i * 2] = kHexLower[data[i] >> 4];
        out[i * 2 + 1] = kHexLower[data[i] & 0x0F];
    }
    return out;
}

// 用 BCrypt 算摘要，返回小写十六进制；失败返回空串
std::string HashHex(LPCWSTR algorithm, const void* data, std::size_t len)
{
    if (data == nullptr) {
        return std::string();
    }

    BCRYPT_ALG_HANDLE alg = nullptr;
    if (BCryptOpenAlgorithmProvider(&alg, algorithm, nullptr, 0) != 0) {
        return std::string();
    }

    std::string result;
    BCRYPT_HASH_HANDLE hash = nullptr;

    // pbHashObject 传 nullptr + cbHashObject 传 0 时由 CNG 自己分配对象缓冲
    if (BCryptCreateHash(alg, &hash, nullptr, 0, nullptr, 0, 0) == 0) {
        DWORD hashLen = 0;
        DWORD written = 0;
        if (BCryptGetProperty(alg, BCRYPT_HASH_LENGTH,
                              reinterpret_cast<PUCHAR>(&hashLen), sizeof(hashLen),
                              &written, 0) == 0)
        {
            // BCryptHashData 的长度是 ULONG，按 1GB 分块喂进去
            const unsigned char* p = static_cast<const unsigned char*>(data);
            bool ok = true;
            std::size_t offset = 0;
            while (offset < len) {
                const ULONG chunk = static_cast<ULONG>(
                    std::min<std::size_t>(len - offset, 0x40000000));
                if (BCryptHashData(hash, const_cast<PUCHAR>(p + offset), chunk, 0) != 0) {
                    ok = false;
                    break;
                }
                offset += chunk;
            }

            if (ok) {
                std::vector<UCHAR> digest(hashLen);
                if (BCryptFinishHash(hash, digest.data(), hashLen, 0) == 0) {
                    result = ToHexLower(digest.data(), digest.size());
                }
            }
        }
        (void)BCryptDestroyHash(hash);
    }

    (void)BCryptCloseAlgorithmProvider(alg, 0);
    return result;
}

// CRC32 查表（标准反射多项式 0xEDB88320）
std::array<std::uint32_t, 256> MakeCrc32Table()
{
    std::array<std::uint32_t, 256> table{};
    for (std::uint32_t i = 0; i < 256; ++i) {
        std::uint32_t c = i;
        for (int k = 0; k < 8; ++k) {
            c = (c & 1u) ? (0xEDB88320u ^ (c >> 1)) : (c >> 1);
        }
        table[i] = c;
    }
    return table;
}

} // anonymous namespace

// ---------------------------------------------------------------------------
//  Base64
// ---------------------------------------------------------------------------
std::string Base64Encode(const void* data, std::size_t len)
{
    if (data == nullptr || len == 0) {
        return std::string();
    }

    const unsigned char* p = static_cast<const unsigned char*>(data);
    std::string out;
    out.reserve((len + 2) / 3 * 4);

    std::size_t i = 0;
    while (i + 3 <= len) {
        const std::uint32_t v = (static_cast<std::uint32_t>(p[i]) << 16) |
                                (static_cast<std::uint32_t>(p[i + 1]) << 8) |
                                static_cast<std::uint32_t>(p[i + 2]);
        out.push_back(kBase64Table[(v >> 18) & 0x3F]);
        out.push_back(kBase64Table[(v >> 12) & 0x3F]);
        out.push_back(kBase64Table[(v >> 6) & 0x3F]);
        out.push_back(kBase64Table[v & 0x3F]);
        i += 3;
    }

    const std::size_t left = len - i;
    if (left == 1) {
        const std::uint32_t v = static_cast<std::uint32_t>(p[i]) << 16;
        out.push_back(kBase64Table[(v >> 18) & 0x3F]);
        out.push_back(kBase64Table[(v >> 12) & 0x3F]);
        out.push_back('=');
        out.push_back('=');
    } else if (left == 2) {
        const std::uint32_t v = (static_cast<std::uint32_t>(p[i]) << 16) |
                                (static_cast<std::uint32_t>(p[i + 1]) << 8);
        out.push_back(kBase64Table[(v >> 18) & 0x3F]);
        out.push_back(kBase64Table[(v >> 12) & 0x3F]);
        out.push_back(kBase64Table[(v >> 6) & 0x3F]);
        out.push_back('=');
    }
    return out;
}

std::string Base64Encode(const std::string& text)
{
    return Base64Encode(text.data(), text.size());
}

bool Base64Decode(const std::string& text, std::string& out)
{
    out.clear();

    std::string decoded;
    decoded.reserve(text.size() / 4 * 3 + 3);

    std::uint32_t buffer = 0;
    int bits = 0;
    bool padded = false;

    for (const char ch : text) {
        if (IsWhite(ch)) {
            continue;
        }
        if (ch == '=') {
            padded = true;
            continue;
        }
        if (padded) {
            return false; // 填充符后面又出现数据，非法
        }

        const int v = Base64Value(ch);
        if (v < 0) {
            return false;
        }

        buffer = ((buffer << 6) | static_cast<std::uint32_t>(v)) & 0xFFFFFFu;
        bits += 6;
        if (bits >= 8) {
            bits -= 8;
            decoded.push_back(static_cast<char>((buffer >> bits) & 0xFFu));
        }
    }

    // 只剩 6 位（整串只有一个有效字符）不可能凑成字节，按非法处理
    if (bits == 6) {
        return false;
    }

    out.swap(decoded);
    return true;
}

bool Base64Decode(const std::string& text, std::vector<std::uint8_t>& out)
{
    out.clear();
    std::string decoded;
    if (!Base64Decode(text, decoded)) {
        return false;
    }
    out.assign(decoded.begin(), decoded.end());
    return true;
}

// ---------------------------------------------------------------------------
//  CRC32
// ---------------------------------------------------------------------------
std::uint32_t Crc32(const void* data, std::size_t len)
{
    static const std::array<std::uint32_t, 256> table = MakeCrc32Table();

    std::uint32_t crc = 0xFFFFFFFFu;
    if (data != nullptr) {
        const unsigned char* p = static_cast<const unsigned char*>(data);
        for (std::size_t i = 0; i < len; ++i) {
            crc = table[(crc ^ p[i]) & 0xFFu] ^ (crc >> 8);
        }
    }
    return crc ^ 0xFFFFFFFFu;
}

std::uint32_t Crc32(const std::string& text)
{
    return Crc32(text.data(), text.size());
}

// ---------------------------------------------------------------------------
//  URL
// ---------------------------------------------------------------------------
std::string UrlEncode(const std::string& text)
{
    std::string out;
    out.reserve(text.size() * 3);

    for (const char ch : text) {
        const unsigned char c = static_cast<unsigned char>(ch);
        const bool unreserved = (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
                                (c >= '0' && c <= '9') || c == '-' || c == '_' ||
                                c == '.' || c == '~';
        if (unreserved) {
            out.push_back(ch);
        } else {
            out.push_back('%');
            out.push_back(kHexUpper[c >> 4]);
            out.push_back(kHexUpper[c & 0x0F]);
        }
    }
    return out;
}

bool UrlDecode(const std::string& text, std::string& out)
{
    out.clear();

    std::string decoded;
    decoded.reserve(text.size());

    for (std::size_t i = 0; i < text.size(); ++i) {
        const char ch = text[i];
        if (ch == '+') {
            decoded.push_back(' ');
            continue;
        }
        if (ch != '%') {
            decoded.push_back(ch);
            continue;
        }

        // % 之后必须紧跟两位十六进制
        if (i + 2 >= text.size()) {
            return false;
        }
        const int hi = HexValue(text[i + 1]);
        const int lo = HexValue(text[i + 2]);
        if (hi < 0 || lo < 0) {
            return false;
        }
        decoded.push_back(static_cast<char>((hi << 4) | lo));
        i += 2;
    }

    out.swap(decoded);
    return true;
}

// ---------------------------------------------------------------------------
//  SHA1 / SHA256
// ---------------------------------------------------------------------------
std::string Sha1Hex(const void* data, std::size_t len)
{
    return HashHex(BCRYPT_SHA1_ALGORITHM, data, len);
}

std::string Sha1Hex(const std::string& text)
{
    return HashHex(BCRYPT_SHA1_ALGORITHM, text.data(), text.size());
}

std::string Sha256Hex(const void* data, std::size_t len)
{
    return HashHex(BCRYPT_SHA256_ALGORITHM, data, len);
}

std::string Sha256Hex(const std::string& text)
{
    return HashHex(BCRYPT_SHA256_ALGORITHM, text.data(), text.size());
}

} // namespace utils
