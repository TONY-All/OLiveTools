#include "core/bili_api_client.hpp"

#include <obs-module.h>

#include <QJsonDocument>
#include <QJsonParseError>
#include <QMetaObject>
#include <QNetworkCookie>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QPointer>
#include <QUrl>
#include <QUrlQuery>

#include "core/bili_protocol.hpp"

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <winhttp.h>
#include <thread>
#include <vector>
#endif

namespace olivetools {

namespace {
constexpr const char *kUserAgent =
    "Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36 "
    "(KHTML, like Gecko) Chrome/120.0.0.0 Safari/537.36";
constexpr int kRequestTimeoutMs = 10000;

#ifdef _WIN32
struct WinHttpHandle {
    HINTERNET h = nullptr;
    ~WinHttpHandle()
    {
        if (h) WinHttpCloseHandle(h);
    }
};

struct WinHttpResponse {
    bool ok = false;
    QByteArray body;
    QMap<QString, QString> setCookies;
    QString error;
};

QString formatWin32Error(DWORD code)
{
    return QStringLiteral("WinHTTP error %1").arg(code);
}

WinHttpResponse executeWinHttpRequest(
    const QUrl &url,
    bool isPost,
    const QByteArray &postBody,
    const QString &cookieHeader,
    bool collectSetCookies,
    const QString &contentTypeOverride = QString())
{
    WinHttpResponse result;

    WinHttpHandle session{WinHttpOpen(
        QString::fromLatin1(kUserAgent).toStdWString().c_str(),
        WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,
        WINHTTP_NO_PROXY_NAME,
        WINHTTP_NO_PROXY_BYPASS,
        0)};
    if (!session.h) {
        result.error = formatWin32Error(GetLastError());
        return result;
    }

    WinHttpSetTimeouts(session.h, kRequestTimeoutMs, kRequestTimeoutMs, kRequestTimeoutMs, kRequestTimeoutMs);

    const bool isHttps = (url.scheme().compare("https", Qt::CaseInsensitive) == 0);
    const std::wstring host = url.host().toStdWString();
    const INTERNET_PORT port = static_cast<INTERNET_PORT>(url.port(isHttps ? INTERNET_DEFAULT_HTTPS_PORT : INTERNET_DEFAULT_HTTP_PORT));

    WinHttpHandle connect{WinHttpConnect(session.h, host.c_str(), port, 0)};
    if (!connect.h) {
        result.error = formatWin32Error(GetLastError());
        return result;
    }

    QString targetPath = url.path(QUrl::FullyEncoded);
    if (targetPath.isEmpty()) targetPath = "/";
    if (url.hasQuery()) {
        targetPath += "?" + url.query(QUrl::FullyEncoded);
    }
    const std::wstring pathW = targetPath.toStdWString();

    const DWORD flags = isHttps ? WINHTTP_FLAG_SECURE : 0;
    WinHttpHandle request{WinHttpOpenRequest(
        connect.h,
        isPost ? L"POST" : L"GET",
        pathW.c_str(),
        nullptr,
        WINHTTP_NO_REFERER,
        WINHTTP_DEFAULT_ACCEPT_TYPES,
        flags)};
    if (!request.h) {
        result.error = formatWin32Error(GetLastError());
        return result;
    }

    DWORD disableCookies = WINHTTP_DISABLE_COOKIES;
    WinHttpSetOption(request.h, WINHTTP_OPTION_DISABLE_FEATURE, &disableCookies, sizeof(disableCookies));

    QString headers;
    headers += "Accept: application/json, text/plain, */*\r\n";
    headers += "Accept-Language: zh-CN,zh;q=0.9\r\n";
    headers += "Referer: https://link.bilibili.com/\r\n";
    if (isPost) {
        const QString ct = contentTypeOverride.isEmpty()
                               ? QStringLiteral("application/x-www-form-urlencoded; charset=UTF-8")
                               : contentTypeOverride;
        headers += "Content-Type: " + ct + "\r\n";
    }
    if (!cookieHeader.isEmpty()) {
        headers += "Cookie: " + cookieHeader + "\r\n";
    }
    const std::wstring headersW = headers.toStdWString();
    WinHttpAddRequestHeaders(
        request.h,
        headersW.c_str(),
        static_cast<DWORD>(headersW.size()),
        WINHTTP_ADDREQ_FLAG_ADD | WINHTTP_ADDREQ_FLAG_REPLACE);

    LPVOID bodyPtr = isPost && !postBody.isEmpty() ? const_cast<char *>(postBody.constData()) : WINHTTP_NO_REQUEST_DATA;
    const DWORD bodyLen = isPost ? static_cast<DWORD>(postBody.size()) : 0;

    if (!WinHttpSendRequest(request.h, WINHTTP_NO_ADDITIONAL_HEADERS, 0, bodyPtr, bodyLen, bodyLen, 0)) {
        result.error = formatWin32Error(GetLastError());
        return result;
    }

    if (!WinHttpReceiveResponse(request.h, nullptr)) {
        result.error = formatWin32Error(GetLastError());
        return result;
    }

    if (collectSetCookies) {
        DWORD index = 0;
        for (;;) {
            DWORD bufSize = 0;
            WinHttpQueryHeaders(
                request.h,
                WINHTTP_QUERY_SET_COOKIE,
                WINHTTP_HEADER_NAME_BY_INDEX,
                WINHTTP_NO_OUTPUT_BUFFER,
                &bufSize,
                &index);
            if (GetLastError() != ERROR_INSUFFICIENT_BUFFER || bufSize == 0) {
                break;
            }
            std::vector<wchar_t> buf(bufSize / sizeof(wchar_t) + 1, 0);
            if (!WinHttpQueryHeaders(
                    request.h,
                    WINHTTP_QUERY_SET_COOKIE,
                    WINHTTP_HEADER_NAME_BY_INDEX,
                    buf.data(),
                    &bufSize,
                    &index)) {
                break;
            }
            const QString line = QString::fromWCharArray(buf.data());
            const int semi = line.indexOf(';');
            const QString pair = (semi >= 0) ? line.left(semi) : line;
            const int eq = pair.indexOf('=');
            if (eq > 0) {
                const QString name = pair.left(eq).trimmed();
                const QString val = pair.mid(eq + 1).trimmed();
                if (!name.isEmpty()) {
                    result.setCookies.insert(name, val);
                }
            }
        }
    }

    for (;;) {
        DWORD avail = 0;
        if (!WinHttpQueryDataAvailable(request.h, &avail)) {
            result.error = formatWin32Error(GetLastError());
            return result;
        }
        if (avail == 0) {
            break;
        }
        std::vector<char> chunk(avail);
        DWORD readBytes = 0;
        if (!WinHttpReadData(request.h, chunk.data(), avail, &readBytes)) {
            result.error = formatWin32Error(GetLastError());
            return result;
        }
        if (readBytes == 0) {
            break;
        }
        result.body.append(chunk.data(), static_cast<qsizetype>(readBytes));
    }

    result.ok = true;
    return result;
}
#endif
} // namespace

BiliApiClient::BiliApiClient(QObject *parent)
    : QObject(parent), nam_(new QNetworkAccessManager(this))
{
}

void BiliApiClient::setCookies(const QMap<QString, QString> &cookies)
{
    cookies_ = cookies;
}

void BiliApiClient::setCookieString(const QString &cookieStr)
{
    cookies_.clear();
    const auto parsed = protocol::parseCookieString(cookieStr.toStdString());
    for (const auto &[k, v] : parsed) {
        cookies_.insert(QString::fromStdString(k), QString::fromStdString(v));
    }
}

QNetworkRequest BiliApiClient::createRequest(const QUrl &url, bool isFormPost) const
{
    QNetworkRequest req(url);
    req.setTransferTimeout(kRequestTimeoutMs);
    req.setRawHeader("User-Agent", kUserAgent);
    req.setRawHeader("Accept", "application/json, text/plain, */*");
    req.setRawHeader("Accept-Language", "zh-CN,zh;q=0.9");
    req.setRawHeader("Referer", "https://link.bilibili.com/");
    if (isFormPost) {
        req.setHeader(QNetworkRequest::ContentTypeHeader, "application/x-www-form-urlencoded; charset=UTF-8");
    }

    if (!cookies_.isEmpty()) {
        std::map<std::string, std::string> stdCookies;
        for (auto it = cookies_.cbegin(); it != cookies_.cend(); ++it) {
            stdCookies[it.key().toStdString()] = it.value().toStdString();
        }
        const std::string cookieHeader = protocol::serializeCookies(stdCookies);
        req.setRawHeader("Cookie", QByteArray::fromStdString(cookieHeader));
    }
    return req;
}

QByteArray BiliApiClient::encodeForm(const QMap<QString, QString> &params)
{
    std::map<std::string, std::string> ordered;
    for (auto it = params.cbegin(); it != params.cend(); ++it) {
        ordered[it.key().toStdString()] = it.value().toStdString();
    }
    return QByteArray::fromStdString(protocol::buildQueryString(ordered));
}

QMap<QString, QString> BiliApiClient::signParams(const QMap<QString, QString> &params)
{
    std::map<std::string, std::string> raw;
    for (auto it = params.cbegin(); it != params.cend(); ++it) {
        raw[it.key().toStdString()] = it.value().toStdString();
    }
    const auto signedMap = protocol::appSign(std::move(raw));
    QMap<QString, QString> out;
    for (const auto &[k, v] : signedMap) {
        out.insert(QString::fromStdString(k), QString::fromStdString(v));
    }
    return out;
}

QString BiliApiClient::maskUrlForLog(const QUrl &url)
{
    QUrl copy = url;
    QUrlQuery query(copy);
    static const QStringList kSensitiveKeys = {
        "uid", "room_id", "key", "token", "csrf", "csrf_token", "access_key", "qrcode_key", "sign",
    };
    bool changed = false;
    for (const QString &key : kSensitiveKeys) {
        if (query.hasQueryItem(key)) {
            const QString val = query.queryItemValue(key);
            query.removeAllQueryItems(key);
            query.addQueryItem(key, QString::fromStdString(protocol::maskString(val.toStdString(), 2, 2)));
            changed = true;
        }
    }
    if (changed) {
        copy.setQuery(query);
    }
    return copy.toString();
}

void BiliApiClient::sendGet(const QString &baseUrl, const QMap<QString, QString> &params, JsonCallback cb)
{
    QUrl url(baseUrl);
    if (!params.isEmpty()) {
        url.setQuery(QString::fromUtf8(encodeForm(params)), QUrl::StrictMode);
    }

    const QString masked = maskUrlForLog(url);
    blog(LOG_DEBUG, "[OLiveTools] GET %s", masked.toUtf8().constData());

#ifdef _WIN32
    QString cookieHeader;
    if (!cookies_.isEmpty()) {
        std::map<std::string, std::string> stdCookies;
        for (auto it = cookies_.cbegin(); it != cookies_.cend(); ++it) {
            stdCookies[it.key().toStdString()] = it.value().toStdString();
        }
        cookieHeader = QString::fromStdString(protocol::serializeCookies(stdCookies));
    }

    QPointer<BiliApiClient> self(this);
    std::thread([self, url, cookieHeader, masked, cb = std::move(cb)]() mutable {
        WinHttpResponse resp = executeWinHttpRequest(url, false, QByteArray(), cookieHeader, false);
        if (!self) return;
        QMetaObject::invokeMethod(
            self,
            [resp = std::move(resp), masked, cb = std::move(cb)]() {
                if (!resp.ok) {
                    blog(LOG_WARNING, "[OLiveTools] GET %s failed: %s", masked.toUtf8().constData(), resp.error.toUtf8().constData());
                    if (cb) cb(false, QJsonObject(), resp.error);
                    return;
                }
                QJsonParseError parseErr{};
                const QJsonDocument doc = QJsonDocument::fromJson(resp.body, &parseErr);
                if (parseErr.error != QJsonParseError::NoError || !doc.isObject()) {
                    const QString err = QStringLiteral("API 返回 JSON 解析失败: %1").arg(parseErr.errorString());
                    blog(LOG_WARNING, "[OLiveTools] GET %s parse error: %s", masked.toUtf8().constData(), err.toUtf8().constData());
                    if (cb) cb(false, QJsonObject(), err);
                    return;
                }
                const QJsonObject obj = doc.object();
                blog(LOG_DEBUG, "[OLiveTools] GET %s -> code=%d", masked.toUtf8().constData(), obj.value("code").toInt(-1));
                if (cb) cb(true, obj, QString());
            },
            Qt::QueuedConnection);
    }).detach();
#else
    QNetworkReply *reply = nam_->get(createRequest(url, false));
    connect(reply, &QNetworkReply::finished, this, [reply, masked, cb = std::move(cb)]() {
        reply->deleteLater();
        if (reply->error() != QNetworkReply::NoError) {
            const QString err = reply->errorString();
            blog(LOG_WARNING, "[OLiveTools] GET %s failed: %s", masked.toUtf8().constData(), err.toUtf8().constData());
            if (cb) cb(false, QJsonObject(), err);
            return;
        }

        QJsonParseError parseErr{};
        const QJsonDocument doc = QJsonDocument::fromJson(reply->readAll(), &parseErr);
        if (parseErr.error != QJsonParseError::NoError || !doc.isObject()) {
            const QString err = QStringLiteral("API 返回 JSON 解析失败: %1").arg(parseErr.errorString());
            blog(LOG_WARNING, "[OLiveTools] GET %s parse error: %s", masked.toUtf8().constData(), err.toUtf8().constData());
            if (cb) cb(false, QJsonObject(), err);
            return;
        }

        const QJsonObject obj = doc.object();
        blog(LOG_DEBUG, "[OLiveTools] GET %s -> code=%d", masked.toUtf8().constData(), obj.value("code").toInt(-1));
        if (cb) cb(true, obj, QString());
    });
#endif
}

void BiliApiClient::sendPostForm(const QString &baseUrl, const QMap<QString, QString> &formData, JsonCallback cb)
{
    const QUrl url(baseUrl);
    const QString masked = maskUrlForLog(url);
    const QByteArray body = encodeForm(formData);
    blog(LOG_DEBUG, "[OLiveTools] POST %s", masked.toUtf8().constData());

#ifdef _WIN32
    QString cookieHeader;
    if (!cookies_.isEmpty()) {
        std::map<std::string, std::string> stdCookies;
        for (auto it = cookies_.cbegin(); it != cookies_.cend(); ++it) {
            stdCookies[it.key().toStdString()] = it.value().toStdString();
        }
        cookieHeader = QString::fromStdString(protocol::serializeCookies(stdCookies));
    }

    QPointer<BiliApiClient> self(this);
    std::thread([self, url, body, cookieHeader, masked, cb = std::move(cb)]() mutable {
        WinHttpResponse resp = executeWinHttpRequest(url, true, body, cookieHeader, false);
        if (!self) return;
        QMetaObject::invokeMethod(
            self,
            [resp = std::move(resp), masked, cb = std::move(cb)]() {
                if (!resp.ok) {
                    blog(LOG_WARNING, "[OLiveTools] POST %s failed: %s", masked.toUtf8().constData(), resp.error.toUtf8().constData());
                    if (cb) cb(false, QJsonObject(), resp.error);
                    return;
                }
                QJsonParseError parseErr{};
                const QJsonDocument doc = QJsonDocument::fromJson(resp.body, &parseErr);
                if (parseErr.error != QJsonParseError::NoError || !doc.isObject()) {
                    const QString err = QStringLiteral("API 返回 JSON 解析失败: %1").arg(parseErr.errorString());
                    blog(LOG_WARNING, "[OLiveTools] POST %s parse error: %s", masked.toUtf8().constData(), err.toUtf8().constData());
                    if (cb) cb(false, QJsonObject(), err);
                    return;
                }
                const QJsonObject obj = doc.object();
                blog(LOG_DEBUG, "[OLiveTools] POST %s -> code=%d", masked.toUtf8().constData(), obj.value("code").toInt(-1));
                if (cb) cb(true, obj, QString());
            },
            Qt::QueuedConnection);
    }).detach();
#else
    QNetworkReply *reply = nam_->post(createRequest(url, true), body);
    connect(reply, &QNetworkReply::finished, this, [reply, masked, cb = std::move(cb)]() {
        reply->deleteLater();
        if (reply->error() != QNetworkReply::NoError) {
            const QString err = reply->errorString();
            blog(LOG_WARNING, "[OLiveTools] POST %s failed: %s", masked.toUtf8().constData(), err.toUtf8().constData());
            if (cb) cb(false, QJsonObject(), err);
            return;
        }

        QJsonParseError parseErr{};
        const QJsonDocument doc = QJsonDocument::fromJson(reply->readAll(), &parseErr);
        if (parseErr.error != QJsonParseError::NoError || !doc.isObject()) {
            const QString err = QStringLiteral("API 返回 JSON 解析失败: %1").arg(parseErr.errorString());
            blog(LOG_WARNING, "[OLiveTools] POST %s parse error: %s", masked.toUtf8().constData(), err.toUtf8().constData());
            if (cb) cb(false, QJsonObject(), err);
            return;
        }

        const QJsonObject obj = doc.object();
        blog(LOG_DEBUG, "[OLiveTools] POST %s -> code=%d", masked.toUtf8().constData(), obj.value("code").toInt(-1));
        if (cb) cb(true, obj, QString());
    });
#endif
}

void BiliApiClient::sendPostMultipart(
    const QString &fullUrl,
    const QMap<QString, QString> &fields,
    const QString &fileFieldName,
    const QString &fileName,
    const QString &fileMime,
    const QByteArray &fileData,
    JsonCallback cb)
{
    const QUrl url(fullUrl);
    const QString masked = maskUrlForLog(url);
    blog(LOG_DEBUG, "[OLiveTools] POST(multipart) %s (%lld bytes)", masked.toUtf8().constData(), static_cast<long long>(fileData.size()));

    const QByteArray boundary = "----OLiveToolsFormBoundary7MA4YWxkTrZu0gW";
    QByteArray body;
    for (auto it = fields.cbegin(); it != fields.cend(); ++it) {
        body += "--" + boundary + "\r\n";
        body += "Content-Disposition: form-data; name=\"" + it.key().toUtf8() + "\"\r\n\r\n";
        body += it.value().toUtf8() + "\r\n";
    }
    body += "--" + boundary + "\r\n";
    body += "Content-Disposition: form-data; name=\"" + fileFieldName.toUtf8() + "\"; filename=\"" + fileName.toUtf8() + "\"\r\n";
    body += "Content-Type: " + fileMime.toUtf8() + "\r\n\r\n";
    body += fileData + "\r\n";
    body += "--" + boundary + "--\r\n";

    const QString contentType = QStringLiteral("multipart/form-data; boundary=%1").arg(QString::fromLatin1(boundary));

#ifdef _WIN32
    QString cookieHeader;
    if (!cookies_.isEmpty()) {
        std::map<std::string, std::string> stdCookies;
        for (auto it = cookies_.cbegin(); it != cookies_.cend(); ++it) {
            stdCookies[it.key().toStdString()] = it.value().toStdString();
        }
        cookieHeader = QString::fromStdString(protocol::serializeCookies(stdCookies));
    }

    QPointer<BiliApiClient> self(this);
    std::thread([self, url, body, cookieHeader, contentType, masked, cb = std::move(cb)]() mutable {
        WinHttpResponse resp = executeWinHttpRequest(url, true, body, cookieHeader, false, contentType);
        if (!self) return;
        QMetaObject::invokeMethod(
            self,
            [resp = std::move(resp), masked, cb = std::move(cb)]() {
                if (!resp.ok) {
                    blog(LOG_WARNING, "[OLiveTools] POST(multipart) %s failed: %s", masked.toUtf8().constData(), resp.error.toUtf8().constData());
                    if (cb) cb(false, QJsonObject(), resp.error);
                    return;
                }
                QJsonParseError parseErr{};
                const QJsonDocument doc = QJsonDocument::fromJson(resp.body, &parseErr);
                if (parseErr.error != QJsonParseError::NoError || !doc.isObject()) {
                    const QString err = QStringLiteral("上传接口返回 JSON 解析失败: %1").arg(parseErr.errorString());
                    blog(LOG_WARNING, "[OLiveTools] POST(multipart) %s parse error: %s", masked.toUtf8().constData(), err.toUtf8().constData());
                    if (cb) cb(false, QJsonObject(), err);
                    return;
                }
                const QJsonObject obj = doc.object();
                blog(LOG_DEBUG, "[OLiveTools] POST(multipart) %s -> code=%d", masked.toUtf8().constData(), obj.value("code").toInt(-1));
                if (cb) cb(true, obj, QString());
            },
            Qt::QueuedConnection);
    }).detach();
#else
    QNetworkRequest req = createRequest(url, false);
    req.setHeader(QNetworkRequest::ContentTypeHeader, contentType);
    QNetworkReply *reply = nam_->post(req, body);
    connect(reply, &QNetworkReply::finished, this, [reply, masked, cb = std::move(cb)]() {
        reply->deleteLater();
        if (reply->error() != QNetworkReply::NoError) {
            const QString err = reply->errorString();
            blog(LOG_WARNING, "[OLiveTools] POST(multipart) %s failed: %s", masked.toUtf8().constData(), err.toUtf8().constData());
            if (cb) cb(false, QJsonObject(), err);
            return;
        }
        QJsonParseError parseErr{};
        const QJsonDocument doc = QJsonDocument::fromJson(reply->readAll(), &parseErr);
        if (parseErr.error != QJsonParseError::NoError || !doc.isObject()) {
            const QString err = QStringLiteral("上传接口返回 JSON 解析失败: %1").arg(parseErr.errorString());
            if (cb) cb(false, QJsonObject(), err);
            return;
        }
        if (cb) cb(true, doc.object(), QString());
    });
#endif
}

void BiliApiClient::downloadBytes(const QString &urlStr, BytesCallback cb)
{
    const QUrl url(urlStr);
    if (!url.isValid() || url.scheme().isEmpty()) {
        if (cb) cb(false, QByteArray(), QStringLiteral("无效的 URL"));
        return;
    }

#ifdef _WIN32
    QPointer<BiliApiClient> self(this);
    std::thread([self, url, cb = std::move(cb)]() mutable {
        WinHttpResponse resp = executeWinHttpRequest(url, false, QByteArray(), QString(), false);
        if (!self) return;
        QMetaObject::invokeMethod(
            self,
            [resp = std::move(resp), cb = std::move(cb)]() {
                if (cb) cb(resp.ok, resp.body, resp.error);
            },
            Qt::QueuedConnection);
    }).detach();
#else
    QNetworkRequest req(url);
    req.setTransferTimeout(kRequestTimeoutMs);
    req.setRawHeader("User-Agent", kUserAgent);
    QNetworkReply *reply = nam_->get(req);
    connect(reply, &QNetworkReply::finished, this, [reply, cb = std::move(cb)]() {
        reply->deleteLater();
        if (reply->error() != QNetworkReply::NoError) {
            if (cb) cb(false, QByteArray(), reply->errorString());
            return;
        }
        if (cb) cb(true, reply->readAll(), QString());
    });
#endif
}

void BiliApiClient::getPassportQrcode(JsonCallback cb)
{
    sendGet("https://passport.bilibili.com/x/passport-login/web/qrcode/generate", {}, std::move(cb));
}

void BiliApiClient::pollPassportQrcode(const QString &qrcodeKey, PollCallback cb)
{
    QUrl url("https://passport.bilibili.com/x/passport-login/web/qrcode/poll");
    url.setQuery(QString::fromUtf8(encodeForm({{"qrcode_key", qrcodeKey}})), QUrl::StrictMode);

#ifdef _WIN32
    QPointer<BiliApiClient> self(this);
    std::thread([self, url, cb = std::move(cb)]() mutable {
        WinHttpResponse resp = executeWinHttpRequest(url, false, QByteArray(), QString(), true);
        if (!self) return;
        QMetaObject::invokeMethod(
            self,
            [resp = std::move(resp), cb = std::move(cb)]() {
                if (!resp.ok) {
                    if (cb) cb(false, QJsonObject(), {}, resp.error);
                    return;
                }
                QJsonParseError parseErr{};
                const QJsonDocument doc = QJsonDocument::fromJson(resp.body, &parseErr);
                if (parseErr.error != QJsonParseError::NoError || !doc.isObject()) {
                    if (cb) cb(false, QJsonObject(), {}, QStringLiteral("登录轮询返回格式错误"));
                    return;
                }
                if (cb) cb(true, doc.object(), resp.setCookies, QString());
            },
            Qt::QueuedConnection);
    }).detach();
#else
    QNetworkRequest req(url);
    req.setTransferTimeout(kRequestTimeoutMs);
    req.setRawHeader("User-Agent", kUserAgent);
    req.setRawHeader("Accept", "application/json, text/plain, */*");
    req.setRawHeader("Accept-Language", "zh-CN,zh;q=0.9");

    QNetworkReply *reply = nam_->get(req);
    connect(reply, &QNetworkReply::finished, this, [reply, cb = std::move(cb)]() {
        reply->deleteLater();
        if (reply->error() != QNetworkReply::NoError) {
            if (cb) cb(false, QJsonObject(), {}, reply->errorString());
            return;
        }

        QMap<QString, QString> setCookies;
        const QVariant cookieVar = reply->header(QNetworkRequest::SetCookieHeader);
        if (cookieVar.isValid()) {
            const auto cookieList = qvariant_cast<QList<QNetworkCookie>>(cookieVar);
            for (const QNetworkCookie &ck : cookieList) {
                setCookies.insert(QString::fromUtf8(ck.name()), QString::fromUtf8(ck.value()));
            }
        }

        QJsonParseError parseErr{};
        const QJsonDocument doc = QJsonDocument::fromJson(reply->readAll(), &parseErr);
        if (parseErr.error != QJsonParseError::NoError || !doc.isObject()) {
            if (cb) cb(false, QJsonObject(), {}, QStringLiteral("登录轮询返回格式错误"));
            return;
        }

        if (cb) cb(true, doc.object(), setCookies, QString());
    });
#endif
}

void BiliApiClient::getUserInfo(JsonCallback cb)
{
    sendGet("https://api.bilibili.com/x/web-interface/nav", {}, std::move(cb));
}

void BiliApiClient::getRoomIdByUid(const QString &uid, JsonCallback cb)
{
    sendGet("https://api.live.bilibili.com/room/v2/Room/room_id_by_uid", {{"uid", uid}}, std::move(cb));
}

void BiliApiClient::getAreaList(JsonCallback cb)
{
    sendGet("https://api.live.bilibili.com/room/v1/Area/getList", {{"show_pinyin", "1"}}, std::move(cb));
}

void BiliApiClient::getRoomInfo(const QString &roomId, JsonCallback cb)
{
    sendGet("https://api.live.bilibili.com/room/v1/Room/get_info", {{"room_id", roomId}}, std::move(cb));
}

void BiliApiClient::getRoomNews(const QString &roomId, const QString &uid, JsonCallback cb)
{
    sendGet(
        "https://api.live.bilibili.com/xlive/app-blink/v1/index/getRoomNews",
        {{"room_id", roomId}, {"uid", uid}},
        std::move(cb));
}

void BiliApiClient::updateTitle(const QString &roomId, const QString &title, const QString &csrf, JsonCallback cb)
{
    sendPostForm(
        "https://api.live.bilibili.com/room/v1/Room/update",
        {
            {"room_id", roomId},
            {"platform", "pc_link"},
            {"title", title},
            {"csrf_token", csrf},
            {"csrf", csrf},
        },
        std::move(cb));
}

void BiliApiClient::updateAnnouncement(
    const QString &roomId,
    const QString &uid,
    const QString &content,
    const QString &csrf,
    JsonCallback cb)
{
    sendPostForm(
        "https://api.live.bilibili.com/xlive/app-blink/v1/index/updateRoomNews",
        {
            {"room_id", roomId},
            {"uid", uid},
            {"content", content},
            {"csrf_token", csrf},
            {"csrf", csrf},
        },
        std::move(cb));
}

void BiliApiClient::updateArea(const QString &roomId, const QString &areaId, const QString &csrf, JsonCallback cb)
{
    sendPostForm(
        "https://api.live.bilibili.com/room/v1/Room/update",
        {
            {"room_id", roomId},
            {"area_id", areaId},
            {"platform", "pc_link"},
            {"csrf_token", csrf},
            {"csrf", csrf},
        },
        std::move(cb));
}

void BiliApiClient::getPreLiveInfo(JsonCallback cb)
{
    sendGet(
        "https://api.live.bilibili.com/xlive/app-blink/v1/preLive/PreLive",
        {
            {"cover", "true"},
            {"platform", "web"},
            {"mobi_app", "web"},
            {"build", "1"},
        },
        std::move(cb));
}

void BiliApiClient::getCoverHistory(JsonCallback cb)
{
    sendGet(
        "https://api.live.bilibili.com/xlive/app-blink/v1/preLive/GetCoverHistory",
        {
            {"platform", "web"},
            {"build", "1"},
        },
        std::move(cb));
}

void BiliApiClient::uploadLiveCoverImage(const QByteArray &jpegBytes, const QString &csrf, JsonCallback cb)
{
    const QString url = QStringLiteral("https://api.bilibili.com/x/upload/web/image?csrf=%1").arg(csrf);
    sendPostMultipart(
        url,
        {
            {"bucket", "live"},
            {"dir", "new_room_cover"},
        },
        QStringLiteral("file"),
        QStringLiteral("cover.jpg"),
        QStringLiteral("image/jpeg"),
        jpegBytes,
        std::move(cb));
}

void BiliApiClient::updatePreLiveCover(const QString &coverUrl, const QString &csrf, JsonCallback cb)
{
    sendPostForm(
        "https://api.live.bilibili.com/xlive/app-blink/v1/preLive/UpdatePreLiveInfo",
        {
            {"platform", "web"},
            {"mobi_app", "web"},
            {"build", "1"},
            {"cover", coverUrl},
            {"coverVertical", ""},
            {"liveDirectionType", "1"},
            {"csrf_token", csrf},
            {"csrf", csrf},
        },
        std::move(cb));
}

void BiliApiClient::getServerTimestamp(JsonCallback cb)
{
    sendGet("https://api.bilibili.com/x/report/click/now", {}, std::move(cb));
}

void BiliApiClient::getHomePageLiveVersion(qint64 ts, JsonCallback cb)
{
    const auto params = signParams({
        {"system_version", "2"},
        {"ts", QString::number(ts)},
    });
    sendGet("https://api.live.bilibili.com/xlive/app-blink/v1/liveVersionInfo/getHomePageLiveVersion", params, std::move(cb));
}

void BiliApiClient::startLive(
    const QString &roomId,
    const QString &areaId,
    const QString &csrf,
    const QString &build,
    const QString &version,
    qint64 ts,
    JsonCallback cb)
{
    const auto data = signParams({
        {"room_id", roomId},
        {"platform", "pc_link"},
        {"area_v2", areaId},
        {"backup_stream", "0"},
        {"csrf_token", csrf},
        {"csrf", csrf},
        {"build", build},
        {"version", version},
        {"ts", QString::number(ts)},
    });
    sendPostForm("https://api.live.bilibili.com/room/v1/Room/startLive", data, std::move(cb));
}

void BiliApiClient::stopLive(const QString &roomId, const QString &csrf, JsonCallback cb)
{
    sendPostForm(
        "https://api.live.bilibili.com/room/v1/Room/stopLive",
        {
            {"room_id", roomId},
            {"platform", "pc_link"},
            {"csrf_token", csrf},
            {"csrf", csrf},
        },
        std::move(cb));
}

} // namespace olivetools
