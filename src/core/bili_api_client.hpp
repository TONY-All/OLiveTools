#pragma once

#include <QJsonObject>
#include <QMap>
#include <QNetworkAccessManager>
#include <QObject>
#include <QString>

#include <functional>

namespace olivetools {

class BiliApiClient : public QObject {
    Q_OBJECT

public:
    using JsonCallback = std::function<void(bool ok, const QJsonObject &json, const QString &error)>;
    using BytesCallback = std::function<void(bool ok, const QByteArray &data, const QString &error)>;
    using PollCallback = std::function<void(
        bool ok,
        const QJsonObject &json,
        const QMap<QString, QString> &setCookies,
        const QString &error)>;

    explicit BiliApiClient(QObject *parent = nullptr);

    void setCookies(const QMap<QString, QString> &cookies);
    void setCookieString(const QString &cookieStr);
    QMap<QString, QString> cookies() const { return cookies_; }
    void clearCookies() { cookies_.clear(); }

    // 通用二进制资源下载（如头像）
    void downloadBytes(const QString &urlStr, BytesCallback cb);

    // 扫码登录
    void getPassportQrcode(JsonCallback cb);
    void pollPassportQrcode(const QString &qrcodeKey, PollCallback cb);

    // 用户与房间信息
    void getUserInfo(JsonCallback cb);
    void getRoomIdByUid(const QString &uid, JsonCallback cb);
    void getAreaList(JsonCallback cb);
    void getRoomInfo(const QString &roomId, JsonCallback cb);
    void getRoomNews(const QString &roomId, const QString &uid, JsonCallback cb);

    // 直播间配置更新
    void updateTitle(const QString &roomId, const QString &title, const QString &csrf, JsonCallback cb);
    void updateAnnouncement(
        const QString &roomId,
        const QString &uid,
        const QString &content,
        const QString &csrf,
        JsonCallback cb);
    void updateArea(const QString &roomId, const QString &areaId, const QString &csrf, JsonCallback cb);

    // 直播间封面（当前封面、云端历史封面、BFS 上传与更新）
    void getPreLiveInfo(JsonCallback cb);
    void getCoverHistory(JsonCallback cb);
    void uploadLiveCoverImage(const QByteArray &jpegBytes, const QString &csrf, JsonCallback cb);
    void updatePreLiveCover(const QString &coverUrl, const QString &csrf, JsonCallback cb);

    // 开关播（三步曲 + 关播）
    void getServerTimestamp(JsonCallback cb);
    void getHomePageLiveVersion(qint64 ts, JsonCallback cb);
    void startLive(
        const QString &roomId,
        const QString &areaId,
        const QString &csrf,
        const QString &build,
        const QString &version,
        qint64 ts,
        JsonCallback cb);
    void stopLive(const QString &roomId, const QString &csrf, JsonCallback cb);

private:
    QNetworkRequest createRequest(const QUrl &url, bool isFormPost) const;
    void sendGet(const QString &baseUrl, const QMap<QString, QString> &params, JsonCallback cb);
    void sendPostForm(const QString &baseUrl, const QMap<QString, QString> &formData, JsonCallback cb);
    void sendPostMultipart(
        const QString &fullUrl,
        const QMap<QString, QString> &fields,
        const QString &fileFieldName,
        const QString &fileName,
        const QString &fileMime,
        const QByteArray &fileData,
        JsonCallback cb);
    static QByteArray encodeForm(const QMap<QString, QString> &params);
    static QMap<QString, QString> signParams(const QMap<QString, QString> &params);
    static QString maskUrlForLog(const QUrl &url);

    QNetworkAccessManager *nam_ = nullptr;
    QMap<QString, QString> cookies_;
};

} // namespace olivetools
