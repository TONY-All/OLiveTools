#include "core/auth_service.hpp"

#include <QJsonObject>

#include "core/bili_api_client.hpp"
#include "core/user_service.hpp"

namespace olivetools {

AuthService::AuthService(BiliApiClient *api, UserService *userService, QObject *parent)
    : QObject(parent), api_(api), userService_(userService)
{
}

void AuthService::generateQrcode(QrcodeCallback cb)
{
    api_->getPassportQrcode([cb = std::move(cb)](bool ok, const QJsonObject &resp, const QString &err) {
        if (!ok || resp.value("code").toInt(-1) != 0) {
            if (cb) {
                cb(false, QString(), QString(), err.isEmpty() ? resp.value("message").toString(QStringLiteral("获取登录二维码失败")) : err);
            }
            return;
        }
        const QJsonObject data = resp.value("data").toObject();
        const QString url = data.value("url").toString();
        const QString key = data.value("qrcode_key").toString();
        if (url.isEmpty() || key.isEmpty()) {
            if (cb) cb(false, QString(), QString(), QStringLiteral("二维码数据为空"));
            return;
        }
        if (cb) cb(true, url, key, QString());
    });
}

void AuthService::pollQrcode(const QString &qrcodeKey, PollStatusCallback cb)
{
    api_->pollPassportQrcode(
        qrcodeKey,
        [this, cb = std::move(cb)](bool ok, const QJsonObject &resp, const QMap<QString, QString> &setCookies, const QString &err) mutable {
            if (!ok) {
                if (cb) cb(QrLoginStatus::Error, QStringLiteral("网络请求失败: %1").arg(err), AccountInfo{});
                return;
            }
            const QJsonObject data = resp.value("data").toObject();
            const int code = data.value("code").toInt(-1);
            const QString msg = data.value("message").toString();

            if (code == 86101) {
                if (cb) cb(QrLoginStatus::WaitingScan, QStringLiteral("请使用 Bilibili App 扫码登录"), AccountInfo{});
                return;
            }
            if (code == 86090) {
                if (cb) cb(QrLoginStatus::ScannedWaiting, QStringLiteral("已扫码，请在手机端确认登录"), AccountInfo{});
                return;
            }
            if (code == 86038) {
                if (cb) cb(QrLoginStatus::Expired, QStringLiteral("二维码已过期，请点击刷新"), AccountInfo{});
                return;
            }
            if (code == 0) {
                userService_->completeLoginWithCookies(
                    setCookies,
                    [cb = std::move(cb)](bool loginOk, const AccountInfo &acc, const QString &loginErr) {
                        if (loginOk) {
                            if (cb) cb(QrLoginStatus::Success, QStringLiteral("登录成功"), acc);
                        } else {
                            if (cb) cb(QrLoginStatus::Error, loginErr, AccountInfo{});
                        }
                    });
                return;
            }

            if (cb) cb(QrLoginStatus::Error, msg.isEmpty() ? QStringLiteral("未知状态码: %1").arg(code) : msg, AccountInfo{});
        });
}

} // namespace olivetools
