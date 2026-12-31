#include "core/bili_protocol.hpp"

#include <array>
#include <cctype>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <sstream>
#include <vector>

namespace olivetools::protocol {

namespace {

// Self-contained RFC 1321 MD5 implementation (no external crypto dependency required).
struct Md5Context {
    uint32_t state[4] = {0x67452301u, 0xefcdab89u, 0x98badcfeu, 0x10325476u};
    uint64_t bitCount = 0;
    uint8_t buffer[64] = {};

    static uint32_t rotl(uint32_t x, uint32_t n) { return (x << n) | (x >> (32u - n)); }

    void transform(const uint8_t block[64])
    {
        static constexpr uint32_t k[64] = {
            0xd76aa478u, 0xe8c7b756u, 0x242070dbu, 0xc1bdceeeu, 0xf57c0fafu, 0x4787c62au, 0xa8304613u, 0xfd469501u,
            0x698098d8u, 0x8b44f7afu, 0xffff5bb1u, 0x895cd7beu, 0x6b901122u, 0xfd987193u, 0xa679438eu, 0x49b40821u,
            0xf61e2562u, 0xc040b340u, 0x265e5a51u, 0xe9b6c7aau, 0xd62f105du, 0x02441453u, 0xd8a1e681u, 0xe7d3fbc8u,
            0x21e1cde6u, 0xc33707d6u, 0xf4d50d87u, 0x455a14edu, 0xa9e3e905u, 0xfcefa3f8u, 0x676f02d9u, 0x8d2a4c8au,
            0xfffa3942u, 0x8771f681u, 0x6d9d6122u, 0xfde5380cu, 0xa4beea44u, 0x4bdecfa9u, 0xf6bb4b60u, 0xbebfbc70u,
            0x289b7ec6u, 0xeaa127fau, 0xd4ef3085u, 0x04881d05u, 0xd9d4d039u, 0xe6db99e5u, 0x1fa27cf8u, 0xc4ac5665u,
            0xf4292244u, 0x432aff97u, 0xab9423a7u, 0xfc93a039u, 0x655b59c3u, 0x8f0ccc92u, 0xffeff47du, 0x85845dd1u,
            0x6fa87e4fu, 0xfe2ce6e0u, 0xa3014314u, 0x4e0811a1u, 0xf7537e82u, 0xbd3af235u, 0x2ad7d2bbu, 0xeb86d391u,
        };
        static constexpr uint32_t s[64] = {
            7, 12, 17, 22, 7, 12, 17, 22, 7, 12, 17, 22, 7, 12, 17, 22,
            5,  9, 14, 20, 5,  9, 14, 20, 5,  9, 14, 20, 5,  9, 14, 20,
            4, 11, 16, 23, 4, 11, 16, 23, 4, 11, 16, 23, 4, 11, 16, 23,
            6, 10, 15, 21, 6, 10, 15, 21, 6, 10, 15, 21, 6, 10, 15, 21,
        };

        uint32_t m[16];
        for (int i = 0; i < 16; ++i) {
            m[i] = static_cast<uint32_t>(block[i * 4]) |
                   (static_cast<uint32_t>(block[i * 4 + 1]) << 8) |
                   (static_cast<uint32_t>(block[i * 4 + 2]) << 16) |
                   (static_cast<uint32_t>(block[i * 4 + 3]) << 24);
        }

        uint32_t a = state[0];
        uint32_t b = state[1];
        uint32_t c = state[2];
        uint32_t d = state[3];

        for (uint32_t i = 0; i < 64; ++i) {
            uint32_t f = 0;
            uint32_t g = 0;
            if (i < 16) {
                f = (b & c) | ((~b) & d);
                g = i;
            } else if (i < 32) {
                f = (d & b) | ((~d) & c);
                g = (5u * i + 1u) % 16u;
            } else if (i < 48) {
                f = b ^ c ^ d;
                g = (3u * i + 5u) % 16u;
            } else {
                f = c ^ (b | (~d));
                g = (7u * i) % 16u;
            }
            const uint32_t temp = d;
            d = c;
            c = b;
            b = b + rotl(a + f + k[i] + m[g], s[i]);
            a = temp;
        }

        state[0] += a;
        state[1] += b;
        state[2] += c;
        state[3] += d;
    }

    void update(const uint8_t *data, std::size_t len)
    {
        std::size_t idx = static_cast<std::size_t>((bitCount / 8) % 64);
        bitCount += static_cast<uint64_t>(len) * 8;
        std::size_t partLen = 64 - idx;
        std::size_t i = 0;

        if (len >= partLen) {
            std::memcpy(&buffer[idx], data, partLen);
            transform(buffer);
            for (i = partLen; i + 63 < len; i += 64) {
                transform(&data[i]);
            }
            idx = 0;
        }
        if (i < len) {
            std::memcpy(&buffer[idx], &data[i], len - i);
        }
    }

    std::array<uint8_t, 16> finalize()
    {
        uint8_t bits[8];
        for (int i = 0; i < 8; ++i) {
            bits[i] = static_cast<uint8_t>((bitCount >> (i * 8)) & 0xffu);
        }

        const std::size_t idx = static_cast<std::size_t>((bitCount / 8) % 64);
        const std::size_t padLen = (idx < 56) ? (56 - idx) : (120 - idx);
        uint8_t padding[64] = {};
        padding[0] = 0x80u;
        update(padding, padLen);
        update(bits, 8);

        std::array<uint8_t, 16> digest{};
        for (int i = 0; i < 4; ++i) {
            digest[i * 4] = static_cast<uint8_t>(state[i] & 0xffu);
            digest[i * 4 + 1] = static_cast<uint8_t>((state[i] >> 8) & 0xffu);
            digest[i * 4 + 2] = static_cast<uint8_t>((state[i] >> 16) & 0xffu);
            digest[i * 4 + 3] = static_cast<uint8_t>((state[i] >> 24) & 0xffu);
        }
        return digest;
    }
};

std::string trimSpaces(const std::string &s)
{
    std::size_t start = 0;
    while (start < s.size() && std::isspace(static_cast<unsigned char>(s[start]))) {
        ++start;
    }
    std::size_t end = s.size();
    while (end > start && std::isspace(static_cast<unsigned char>(s[end - 1]))) {
        --end;
    }
    return s.substr(start, end - start);
}

int hexVal(char c)
{
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

std::string urlDecode(const std::string &input)
{
    std::string out;
    out.reserve(input.size());
    for (std::size_t i = 0; i < input.size(); ++i) {
        if (input[i] == '%' && i + 2 < input.size()) {
            const int hi = hexVal(input[i + 1]);
            const int lo = hexVal(input[i + 2]);
            if (hi >= 0 && lo >= 0) {
                out.push_back(static_cast<char>((hi << 4) | lo));
                i += 2;
                continue;
            }
        }
        out.push_back(input[i]);
    }
    return out;
}

} // namespace

std::string md5Hex(const std::string &input)
{
    Md5Context ctx;
    ctx.update(reinterpret_cast<const uint8_t *>(input.data()), input.size());
    const auto digest = ctx.finalize();

    static constexpr char kHex[] = "0123456789abcdef";
    std::string out;
    out.reserve(32);
    for (uint8_t byte : digest) {
        out.push_back(kHex[(byte >> 4) & 0x0f]);
        out.push_back(kHex[byte & 0x0f]);
    }
    return out;
}

std::string urlEncodeForm(const std::string &input)
{
    static constexpr char kHex[] = "0123456789ABCDEF";
    std::string out;
    out.reserve(input.size() * 2);

    for (unsigned char c : input) {
        if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') ||
            c == '-' || c == '_' || c == '.' || c == '~') {
            out.push_back(static_cast<char>(c));
        } else if (c == ' ') {
            out.push_back('+');
        } else {
            out.push_back('%');
            out.push_back(kHex[(c >> 4) & 0x0f]);
            out.push_back(kHex[c & 0x0f]);
        }
    }
    return out;
}

std::string buildQueryString(const std::map<std::string, std::string> &params)
{
    std::string out;
    bool first = true;
    for (const auto &[k, v] : params) {
        if (!first) {
            out.push_back('&');
        }
        first = false;
        out += urlEncodeForm(k);
        out.push_back('=');
        out += urlEncodeForm(v);
    }
    return out;
}

std::map<std::string, std::string> appSign(std::map<std::string, std::string> params)
{
    params["appkey"] = kAppKey;
    const std::string query = buildQueryString(params);
    params["sign"] = md5Hex(query + kAppSec);
    return params;
}

std::string maskString(const std::string &s, std::size_t visibleStart, std::size_t visibleEnd)
{
    if (s.empty()) {
        return "";
    }
    if (s.size() <= visibleStart + visibleEnd) {
        return std::string(s.size(), '*');
    }
    return s.substr(0, visibleStart) + "*****" + s.substr(s.size() - visibleEnd);
}

std::map<std::string, std::string> parseCookieString(const std::string &cookieStr)
{
    std::map<std::string, std::string> cookies;
    std::size_t start = 0;
    while (start < cookieStr.size()) {
        std::size_t end = cookieStr.find(';', start);
        if (end == std::string::npos) {
            end = cookieStr.size();
        }
        const std::string token = trimSpaces(cookieStr.substr(start, end - start));
        const std::size_t eq = token.find('=');
        if (eq != std::string::npos && eq > 0) {
            const std::string key = trimSpaces(token.substr(0, eq));
            const std::string val = urlDecode(trimSpaces(token.substr(eq + 1)));
            if (!key.empty()) {
                cookies[key] = val;
            }
        }
        start = end + 1;
    }
    return cookies;
}

std::string serializeCookies(const std::map<std::string, std::string> &cookies)
{
    std::string out;
    bool first = true;
    for (const auto &[k, v] : cookies) {
        if (!first) {
            out += "; ";
        }
        first = false;
        out += k + "=" + v;
    }
    return out;
}

std::string composeSrtUrl(const std::string &addr, const std::string &code)
{
    if (addr.empty()) {
        return "";
    }
    if (code.empty()) {
        return addr;
    }
    // B站 SRT 推流码通常以 "?streamid=..." 开头或直接为 query 参数
    if (code[0] == '?') {
        if (addr.find('?') != std::string::npos) {
            return addr + "&" + code.substr(1);
        }
        return addr + code;
    }
    if (code.rfind("streamid=", 0) == 0) {
        return addr + (addr.find('?') == std::string::npos ? "?" : "&") + code;
    }
    return addr + (addr.find('?') == std::string::npos ? "?streamid=" : "&streamid=") + code;
}

bool isStandardSrtUrl(const std::string &addr)
{
    if (addr.size() < 6) return false;
    std::string prefix = addr.substr(0, 6);
    for (char &c : prefix) {
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    }
    return prefix == "srt://";
}

std::string buildFaceVerifyUrl60043(const std::string &uid)
{
    return "https://www.bilibili.com/blackboard/live/face-auth-middle.html?source_event=400&mid=" + uid;
}

} // namespace olivetools::protocol
