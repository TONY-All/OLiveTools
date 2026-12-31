#include "core/bili_api_client.hpp"

#include <obs-module.h>

#include <QJsonDocument>
#include <QJsonParseError>
#include <QNetworkCookie>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QUrl>
#include <QUrlQuery>

#include "core/bili_protocol.hpp"

namespace olivetools {

namespace {
constexpr const char *kUserAgent =
    "Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36 "
    "(KHTML, like Gecko) Chrome/120.0.0.0 Safari/537.36";
constexpr int kRequestTimeoutMs = 10000;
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
}

void BiliApiClient::sendPostForm(const QString &baseUrl, const QMap<QString, QString> &formData, JsonCallback cb)
{
    const QUrl url(baseUrl);
    const QString masked = maskUrlForLog(url);
    blog(LOG_DEBUG, "[OLiveTools] POST %s", masked.toUtf8().constData());

    QNetworkReply *reply = nam_->post(createRequest(url, true), encodeForm(formData));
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
}

void BiliApiClient::getPassportQrcode(JsonCallback cb)
{
    sendGet("https://passport.bilibili.com/x/passport-login/web/qrcode/generate", {}, std::move(cb));
}

void BiliApiClient::pollPassportQrcode(const QString &qrcodeKey, PollCallback cb)
{
    QUrl url("https://passport.bilibili.com/x/passport-login/web/qrcode/poll");
    url.setQuery(QString::fromUtf8(encodeForm({{"qrcode_key", qrcodeKey}})), QUrl::StrictMode);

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
