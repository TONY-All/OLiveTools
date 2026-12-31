#pragma once

#include <cstddef>
#include <map>
#include <string>

namespace olivetools::protocol {

// B站直播姬 APP 签名密钥（参考 ChaceQC/bilibili_live_stream_code）
inline constexpr const char *kAppKey = "aae92bc66f3edfab";
inline constexpr const char *kAppSec = "af125a0d5279fd576c1b4418a3e8276d";

// 计算标准小写 32 位十六进制 MD5
std::string md5Hex(const std::string &input);

// 表单 URL 编码（行为对齐 Python urllib.parse.quote_plus / urlencode）
std::string urlEncodeForm(const std::string &input);
std::string buildQueryString(const std::map<std::string, std::string> &params);

// 为请求参数生成 B 站 APP 签名（添加 appkey 与 sign）
std::map<std::string, std::string> appSign(std::map<std::string, std::string> params);

// 敏感字段脱敏（用于日志输出）
std::string maskString(const std::string &s, std::size_t visibleStart = 2, std::size_t visibleEnd = 2);

// Cookie 字符串解析与序列化
std::map<std::string, std::string> parseCookieString(const std::string &cookieStr);
std::string serializeCookies(const std::map<std::string, std::string> &cookies);

// 拼接 SRT 完整推流 URL（用于 OBS rtmp_custom server 字段）
std::string composeSrtUrl(const std::string &addr, const std::string &code);

// 判断是否为标准 srt:// 协议（排除 B 站私有 rtmpsrt://）
bool isStandardSrtUrl(const std::string &addr);

// 构造 60043 人脸认证二维码 URL
std::string buildFaceVerifyUrl60043(const std::string &uid);

} // namespace olivetools::protocol
