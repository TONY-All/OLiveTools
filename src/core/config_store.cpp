#include "core/config_store.hpp"

#include <obs-module.h>

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>

namespace olivetools {

ConfigStore::ConfigStore(QString configFilePath)
    : configFilePath_(std::move(configFilePath))
{
}

bool ConfigStore::load()
{
    accounts_.clear();
    currentUid_.clear();
    settings_ = AppSettings{};

    if (configFilePath_.isEmpty()) {
        return false;
    }

    QFile file(configFilePath_);
    if (!file.exists()) {
        return true;
    }
    if (!file.open(QIODevice::ReadOnly)) {
        blog(LOG_WARNING, "[OLiveTools] Failed to open config file: %s", configFilePath_.toUtf8().constData());
        return false;
    }

    QJsonParseError err{};
    const QJsonDocument doc = QJsonDocument::fromJson(file.readAll(), &err);
    if (err.error != QJsonParseError::NoError || !doc.isObject()) {
        blog(LOG_WARNING, "[OLiveTools] Invalid config JSON: %s", err.errorString().toUtf8().constData());
        return false;
    }

    const QJsonObject root = doc.object();
    currentUid_ = root.value("current_uid").toString();

    const QJsonObject usersObj = root.value("users").toObject();
    for (auto it = usersObj.constBegin(); it != usersObj.constEnd(); ++it) {
        if (!it.value().isObject()) continue;
        const QJsonObject u = it.value().toObject();
        AccountInfo acc;
        acc.uid = u.value("uid").toString(it.key());
        acc.uname = u.value("uname").toString();
        acc.face = u.value("face").toString();
        acc.cookie = u.value("cookie").toString();
        acc.roomId = u.value("roomId").toString();
        acc.csrf = u.value("csrf").toString();
        acc.level = u.value("level").toInt(0);
        acc.lastTitle = u.value("last_title").toString();
        acc.lastAnnouncement = u.value("last_announcement").toString();
        acc.lastAreaId = u.value("last_area_id").toString();

        const QJsonArray areaNames = u.value("last_area_name").toArray();
        if (areaNames.size() >= 1) acc.lastParentAreaName = areaNames.at(0).toString();
        if (areaNames.size() >= 2) acc.lastSubAreaName = areaNames.at(1).toString();

        if (!acc.uid.isEmpty()) {
            accounts_.insert(acc.uid, acc);
        }
    }

    const QJsonObject sObj = root.value("settings").toObject();
    if (!sObj.isEmpty()) {
        settings_.autoApplyObsService = sObj.value("auto_apply_obs_service").toBool(true);
        settings_.autoStartObsStreaming = sObj.value("auto_start_obs_streaming").toBool(false);
        const int stopBehavior = sObj.value("obs_stop_behavior").toInt(static_cast<int>(ObsStopBehavior::Confirm));
        if (stopBehavior >= 0 && stopBehavior <= 2) {
            settings_.obsStopBehavior = static_cast<ObsStopBehavior>(stopBehavior);
        }
        const int proto = sObj.value("preferred_protocol").toInt(static_cast<int>(StreamProtocol::Rtmp1));
        if (proto == static_cast<int>(StreamProtocol::Rtmp1) || proto == static_cast<int>(StreamProtocol::Rtmp2)) {
            settings_.preferredProtocol = static_cast<StreamProtocol>(proto);
        } else {
            settings_.preferredProtocol = StreamProtocol::Rtmp1;
        }
        const int delaySec = sObj.value("stop_live_delay_seconds").toInt(10);
        settings_.stopLiveDelaySeconds = qBound(0, delaySec, 60);
    }

    return true;
}

bool ConfigStore::save() const
{
    if (configFilePath_.isEmpty()) {
        return false;
    }

    const QFileInfo fi(configFilePath_);
    QDir dir = fi.dir();
    if (!dir.exists() && !dir.mkpath(".")) {
        blog(LOG_ERROR, "[OLiveTools] Failed to create config dir: %s", dir.absolutePath().toUtf8().constData());
        return false;
    }

    QJsonObject usersObj;
    for (auto it = accounts_.cbegin(); it != accounts_.cend(); ++it) {
        const AccountInfo &acc = it.value();
        QJsonObject u;
        u["uid"] = acc.uid;
        u["uname"] = acc.uname;
        u["face"] = acc.face;
        u["cookie"] = acc.cookie;
        u["roomId"] = acc.roomId;
        u["csrf"] = acc.csrf;
        u["level"] = acc.level;
        u["last_title"] = acc.lastTitle;
        u["last_announcement"] = acc.lastAnnouncement;
        u["last_area_id"] = acc.lastAreaId;
        QJsonArray areaNames;
        if (!acc.lastParentAreaName.isEmpty() || !acc.lastSubAreaName.isEmpty()) {
            areaNames.append(acc.lastParentAreaName);
            areaNames.append(acc.lastSubAreaName);
        }
        u["last_area_name"] = areaNames;
        usersObj[acc.uid] = u;
    }

    QJsonObject sObj;
    sObj["auto_apply_obs_service"] = settings_.autoApplyObsService;
    sObj["auto_start_obs_streaming"] = settings_.autoStartObsStreaming;
    sObj["obs_stop_behavior"] = static_cast<int>(settings_.obsStopBehavior);
    sObj["preferred_protocol"] = static_cast<int>(settings_.preferredProtocol);
    sObj["stop_live_delay_seconds"] = settings_.stopLiveDelaySeconds;

    QJsonObject root;
    root["current_uid"] = currentUid_;
    root["users"] = usersObj;
    root["settings"] = sObj;

    QSaveFile file(configFilePath_);
    if (!file.open(QIODevice::WriteOnly)) {
        blog(LOG_ERROR, "[OLiveTools] Failed to open config for write: %s", configFilePath_.toUtf8().constData());
        return false;
    }
    file.write(QJsonDocument(root).toJson(QJsonDocument::Indented));
    if (!file.commit()) {
        blog(LOG_ERROR, "[OLiveTools] Failed to commit config file: %s", configFilePath_.toUtf8().constData());
        return false;
    }
    return true;
}

AccountInfo ConfigStore::currentAccount() const
{
    if (!currentUid_.isEmpty() && accounts_.contains(currentUid_)) {
        return accounts_.value(currentUid_);
    }
    return AccountInfo{};
}

QVector<AccountInfo> ConfigStore::allAccounts() const
{
    QVector<AccountInfo> list;
    list.reserve(accounts_.size());
    for (auto it = accounts_.cbegin(); it != accounts_.cend(); ++it) {
        list.push_back(it.value());
    }
    return list;
}

void ConfigStore::upsertAccount(const AccountInfo &account)
{
    if (account.uid.isEmpty()) return;
    accounts_.insert(account.uid, account);
}

void ConfigStore::removeAccount(const QString &uid)
{
    accounts_.remove(uid);
    if (currentUid_ == uid) {
        currentUid_.clear();
    }
}

} // namespace olivetools
