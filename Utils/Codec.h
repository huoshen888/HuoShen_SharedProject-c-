#pragma once
// ============================================================================
//  Codec.h —— 编解码（Base64 / CRC32 / URL / SHA1 / SHA256）
//
//  说明：
//    * Base64 / CRC32 / URL 只用标准库实现
//    * SHA1 / SHA256 基于 Windows CNG（BCrypt），与本工程 MD5.h 的 CryptoAPI
//      用法配成一套；MD5 本身仍留在 MD5.h，不在这里重复实现
//    * 输出统一小写十六进制；失败返回空串
// ============================================================================
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace utils {

// ---------------------------------------------------------------------------
//  Base64（标准字母表 + '=' 填充）
// ---------------------------------------------------------------------------

std::string Base64Encode(const void* data, std::size_t len);
std::string Base64Encode(const std::string& text);

// 解码：容忍换行 / 空格等空白，也容忍省略结尾 '='；
// 出现非法字符或非法长度时返回 false 且 out 清空。
bool Base64Decode(const std::string& text, std::string& out);
bool Base64Decode(const std::string& text, std::vector<std::uint8_t>& out);

// ---------------------------------------------------------------------------
//  CRC32（标准多项式 0xEDB88320，初值与结果异或均为 0xFFFFFFFF）
// ---------------------------------------------------------------------------

// 空数据（len = 0）返回 0，这是 CRC32 对空串的标准结果。
std::uint32_t Crc32(const void* data, std::size_t len);
std::uint32_t Crc32(const std::string& text);

// ---------------------------------------------------------------------------
//  URL 编解码
// ---------------------------------------------------------------------------

// 只保留 A-Z a-z 0-9 - _ . ~，其余一律 %XX（大写）；空格编码为 %20，不是 '+'。
std::string UrlEncode(const std::string& text);

// 解码：'+' 还原为空格，%XX 还原为字节；% 后不是两位十六进制时返回 false 且 out 清空。
bool UrlDecode(const std::string& text, std::string& out);

// ---------------------------------------------------------------------------
//  SHA1 / SHA256（BCrypt）
//  返回 40 / 64 位小写十六进制；空数据也能正常算出摘要（SHA1 空串是
//  da39a3ee5e6b4b0d3255bfef95601890afd80709）；data 为空指针返回空串。
// ---------------------------------------------------------------------------

std::string Sha1Hex(const void* data, std::size_t len);
std::string Sha1Hex(const std::string& text);
std::string Sha256Hex(const void* data, std::size_t len);
std::string Sha256Hex(const std::string& text);

} // namespace utils
