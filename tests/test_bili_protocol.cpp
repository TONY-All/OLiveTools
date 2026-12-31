#include <cassert>
#include <iostream>
#include <map>
#include <string>

#include "core/bili_protocol.hpp"
#include "qrcodegen.hpp"

using namespace olivetools::protocol;

static void testMd5()
{
    assert(md5Hex("") == "d41d8cd98f00b204e9800998ecf8427e");
    assert(md5Hex("abc") == "900150983cd24fb0d6963f7d28e17f72");
    assert(md5Hex("message digest") == "f96b697d7cb7938d525a2f31aaf161d0");
}

static void testAppSign()
{
    // Verified against Python BilibiliApi._appsign:
    // params = {"system_version": "2", "ts": "1700000000"}
    // query = "appkey=aae92bc66f3edfab&system_version=2&ts=1700000000"
    // md5(query + "af125a0d5279fd576c1b4418a3e8276d")
    const auto signedParams = appSign({
        {"system_version", "2"},
        {"ts", "1700000000"},
    });
    assert(signedParams.at("appkey") == kAppKey);
    const std::string expectedQuery = "appkey=aae92bc66f3edfab&system_version=2&ts=1700000000";
    assert(signedParams.at("sign") == md5Hex(expectedQuery + kAppSec));
}

static void testMaskString()
{
    assert(maskString("") == "");
    assert(maskString("1234", 2, 2) == "****");
    assert(maskString("123456789", 2, 2) == "12*****89");
}

static void testCookieParseAndSerialize()
{
    const auto parsed = parseCookieString("SESSDATA=abc%2Cdef; bili_jct=xyz123; DedeUserID=10086");
    assert(parsed.at("SESSDATA") == "abc,def");
    assert(parsed.at("bili_jct") == "xyz123");
    assert(parsed.at("DedeUserID") == "10086");

    const std::string serialized = serializeCookies(parsed);
    assert(serialized.find("bili_jct=xyz123") != std::string::npos);
    assert(serialized.find("DedeUserID=10086") != std::string::npos);
}

static void testComposeSrtUrl()
{
    assert(composeSrtUrl("srt://example.com:9000", "?streamid=#!::r=live/123") ==
           "srt://example.com:9000?streamid=#!::r=live/123");
    assert(composeSrtUrl("srt://example.com:9000", "streamid=#!::r=live/123") ==
           "srt://example.com:9000?streamid=#!::r=live/123");
    assert(composeSrtUrl("srt://example.com:9000?latency=200", "?streamid=abc") ==
           "srt://example.com:9000?latency=200&streamid=abc");
    assert(composeSrtUrl("srt://example.com:9000", "raw_stream_id") ==
           "srt://example.com:9000?streamid=raw_stream_id");
    assert(isStandardSrtUrl("srt://example.com:9000"));
    assert(!isStandardSrtUrl("rtmpsrt://live-push.bilivideo.com/live-bvc/"));
    assert(!isStandardSrtUrl("rtmp://live-push.bilivideo.com/live-bvc/"));
}

static void testFaceVerifyUrl60043()
{
    assert(buildFaceVerifyUrl60043("12345") ==
           "https://www.bilibili.com/blackboard/live/face-auth-middle.html?source_event=400&mid=12345");
}

static void testQrCodeGen()
{
    const auto qr = qrcodegen::QrCode::encodeText("https://passport.bilibili.com/h5-app/passport/login/scan", qrcodegen::QrCode::Ecc::MEDIUM);
    assert(qr.getSize() >= 21);
}

int main()
{
    testMd5();
    testAppSign();
    testMaskString();
    testCookieParseAndSerialize();
    testComposeSrtUrl();
    testFaceVerifyUrl60043();
    testQrCodeGen();
    std::cout << "All OLiveTools protocol tests passed!" << std::endl;
    return 0;
}
