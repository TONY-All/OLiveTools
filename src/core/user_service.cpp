#include "core/user_service.hpp"

#include <obs-module.h>

#include <QJsonObject>

#include "core/bili_api_client.hpp"
#include "core/bili_protocol.hpp"
#include "core/config_store.hpp"

namespace olivetools {

UserService::UserService(BiliApiClient *api, ConfigStore *store, QObject *parent)
    : QObject(parent), api_(api), store_(store)
{
}

bool UserService::initFromConfig()
{
    store_->load();
    currentAccount_ = store_->currentAccount();
    if (currentAccount_.isValid()) {
        applyAccountToClient(currentAccount_);
        blog(
            LOG_INFO,
            "[OLiveTools] Restored account: %s (%s)",
            currentAccount_.uname.toUtf8().constData(),
            protocol::maskString(currentAccount_.uid.toStdString()).c_str());
        return true;
    }
    api_->clearCookies();
    return false;
}

QVector<AccountInfo> UserService::allAccounts() const
{
    return store_->allAccounts();
}

AppSettings UserService::settings() const
{
    return store_->settings();
}

void UserService::saveSettings(const AppSettings &settings)
{
    store_->setSettings(settings);
    store_->save();
}

void UserService::applyAccountToClient(const AccountInfo &acc)
{
    if (acc.isValid()) {
        api_->setCookieString(acc.cookie);
    } else {
        api_->clearCookies();
    }
}

void UserService::completeLoginWithCookies(const QMap<QString, QString> &cookies, AccountCallback cb)
{
    const QString uid = cookies.value("DedeUserID");
    const QString csrf = cookies.value("bili_jct");
    if (uid.isEmpty() || csrf.isEmpty()) {
        if (cb) cb(false, AccountInfo{}, QStringLiteral("登录返回的 Cookie 不完整"));
        return;
    }

    std::map<std::string, std::string> stdCookies;
    for (auto it = cookies.cbegin(); it != cookies.cend(); ++it) {
        stdCookies[it.key().toStdString()] = it.value().toStdString();
    }
    const QString cookieStr = QString::fromStdString(protocol::serializeCookies(stdCookies));

    api_->setCookies(cookies);

    // Step 1: 通过 UID 查询直播间 ID
    api_->getRoomIdByUid(uid, [this, uid, csrf, cookieStr, cb = std::move(cb)](bool ok, const QJsonObject &roomResp, const QString &err) mutable {
        QString roomId;
        if (ok && roomResp.value("code").toInt(-1) == 0) {
            roomId = QString::number(roomResp.value("data").toObject().value("room_id").toInteger(0));
        } else if (ok && roomResp.value("code").toInt(-1) == 404) {
            api_->clearCookies();
            if (cb) cb(false, AccountInfo{}, QStringLiteral("该账号未开通直播间，请先前往 B 站开通。"));
            return;
        } else if (!ok) {
            api_->clearCookies();
            if (cb) cb(false, AccountInfo{}, QStringLiteral("获取直播间 ID 失败: %1").arg(err));
            return;
        }

        // Step 2: 获取用户基本信息（同时作为 room_id 兜底）
        api_->getUserInfo([this, uid, csrf, cookieStr, roomId, cb = std::move(cb)](bool navOk, const QJsonObject &navResp, const QString &navErr) mutable {
            if (!navOk || navResp.value("code").toInt(-1) != 0) {
                api_->clearCookies();
                if (cb) cb(false, AccountInfo{}, QStringLiteral("获取用户信息失败: %1").arg(navErr.isEmpty() ? navResp.value("message").toString() : navErr));
                return;
            }

            const QJsonObject data = navResp.value("data").toObject();
            QString finalRoomId = roomId;
            if (finalRoomId.isEmpty() || finalRoomId == "0") {
                const qint64 fallbackRid = data.value("live_room").toObject().value("roomid").toInteger(0);
                if (fallbackRid > 0) {
                    finalRoomId = QString::number(fallbackRid);
                }
            }
            if (finalRoomId.isEmpty() || finalRoomId == "0") {
                api_->clearCookies();
                if (cb) cb(false, AccountInfo{}, QStringLiteral("该账号未开通直播间，请先前往 B 站开通。"));
                return;
            }

            AccountInfo acc = store_->hasAccount(uid) ? store_->account(uid) : AccountInfo{};
            acc.uid = uid;
            acc.uname = data.value("uname").toString(QStringLiteral("未知用户"));
            acc.face = data.value("face").toString();
            acc.level = data.value("level_info").toObject().value("current_level").toInt(0);
            acc.cookie = cookieStr;
            acc.csrf = csrf;
            acc.roomId = finalRoomId;

            store_->upsertAccount(acc);
            store_->setCurrentUid(uid);
            store_->save();

            currentAccount_ = acc;
            emit accountChanged(currentAccount_);
            if (cb) cb(true, currentAccount_, QString());
        });
    });
}

void UserService::refreshCurrentUser(AccountCallback cb)
{
    if (!currentAccount_.isValid()) {
        if (cb) cb(false, AccountInfo{}, QStringLiteral("未登录"));
        return;
    }

    api_->getUserInfo([this, cb = std::move(cb)](bool ok, const QJsonObject &resp, const QString &err) {
        if (!ok || resp.value("code").toInt(-1) != 0) {
            if (cb) cb(false, currentAccount_, err.isEmpty() ? resp.value("message").toString(QStringLiteral("登录态已失效，请重新登录")) : err);
            return;
        }
        const QJsonObject data = resp.value("data").toObject();
        if (!data.value("isLogin").toBool(false)) {
            if (cb) cb(false, currentAccount_, QStringLiteral("登录已过期，请重新扫码登录"));
            return;
        }

        currentAccount_.uname = data.value("uname").toString(currentAccount_.uname);
        currentAccount_.face = data.value("face").toString(currentAccount_.face);
        currentAccount_.level = data.value("level_info").toObject().value("current_level").toInt(currentAccount_.level);

        store_->upsertAccount(currentAccount_);
        store_->save();
        emit accountChanged(currentAccount_);
        if (cb) cb(true, currentAccount_, QString());
    });
}

bool UserService::switchAccount(const QString &uid)
{
    if (!store_->hasAccount(uid)) {
        return false;
    }
    store_->setCurrentUid(uid);
    store_->save();
    currentAccount_ = store_->account(uid);
    applyAccountToClient(currentAccount_);
    emit accountChanged(currentAccount_);
    return true;
}

bool UserService::logoutAccount(const QString &uid)
{
    if (!store_->hasAccount(uid)) {
        return false;
    }
    const bool wasCurrent = (currentAccount_.uid == uid);
    store_->removeAccount(uid);
    store_->save();

    if (wasCurrent) {
        currentAccount_ = AccountInfo{};
        api_->clearCookies();
        emit accountChanged(currentAccount_);
    }
    return true;
}

void UserService::updateCurrentRoomFields(
    const QString &title,
    const QString &announcement,
    const QString &areaId,
    const QString &parentAreaName,
    const QString &subAreaName)
{
    if (!currentAccount_.isValid()) return;
    if (!title.isNull()) currentAccount_.lastTitle = title;
    if (!announcement.isNull()) currentAccount_.lastAnnouncement = announcement;
    if (!areaId.isEmpty()) currentAccount_.lastAreaId = areaId;
    if (!parentAreaName.isEmpty()) currentAccount_.lastParentAreaName = parentAreaName;
    if (!subAreaName.isEmpty()) currentAccount_.lastSubAreaName = subAreaName;

    store_->upsertAccount(currentAccount_);
    store_->save();
}

} // namespace olivetools
