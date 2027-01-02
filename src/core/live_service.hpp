#pragma once

#include <QObject>
#include <QString>
#include <QVector>

#include <functional>

#include "core/models.hpp"

namespace olivetools {

class BiliApiClient;
class UserService;

class LiveService : public QObject {
    Q_OBJECT

public:
    using SimpleCallback = std::function<void(bool ok, const QString &message)>;
    using PartitionsCallback = std::function<void(bool ok, const QVector<AreaCategory> &categories, const QString &error)>;
    using RoomProfileCallback = std::function<void(bool ok, const RoomProfile &profile, const QString &error)>;
    using StartLiveCallback = std::function<void(const StartLiveResult &result)>;
    using CoverInfoCallback = std::function<void(bool ok, const CoverInfo &cover, const QString &error)>;
    using CoverHistoryCallback = std::function<void(bool ok, const QVector<CoverHistoryItem> &items, const QString &error)>;

    LiveService(BiliApiClient *api, UserService *userService, QObject *parent = nullptr);

    bool isLive() const { return isLive_; }
    void setLiveState(bool live);

    const QVector<AreaCategory> &cachedPartitions() const { return partitions_; }
    QString findAreaId(const QString &parentName, const QString &subName) const;
    QPair<QString, QString> findAreaNamesById(const QString &areaId) const;

    void fetchPartitions(PartitionsCallback cb);
    void syncRoomProfile(RoomProfileCallback cb);
    void updateTitle(const QString &title, SimpleCallback cb);
    void updateAnnouncement(const QString &announcement, SimpleCallback cb);
    void updateArea(const QString &parentName, const QString &subName, SimpleCallback cb);

    void startLive(const QString &parentName, const QString &subName, StartLiveCallback cb);
    void stopLive(SimpleCallback cb);

    // 直播间封面管理
    void fetchCoverInfo(CoverInfoCallback cb);
    void fetchCoverHistory(CoverHistoryCallback cb);
    void switchCoverUrl(const QString &coverUrl, SimpleCallback cb);
    void uploadAndSubmitCover(const QByteArray &jpegBytes, SimpleCallback cb);

signals:
    void liveStateChanged(bool isLive);

private:
    BiliApiClient *api_ = nullptr;
    UserService *userService_ = nullptr;
    QVector<AreaCategory> partitions_;
    bool isLive_ = false;
};

} // namespace olivetools
