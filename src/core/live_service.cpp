#include "core/live_service.hpp"

#include <obs-module.h>

#include <QJsonArray>
#include <QJsonObject>

#include "core/bili_api_client.hpp"
#include "core/bili_protocol.hpp"
#include "core/user_service.hpp"

namespace olivetools {

LiveService::LiveService(BiliApiClient *api, UserService *userService, QObject *parent)
    : QObject(parent), api_(api), userService_(userService)
{
}

void LiveService::setLiveState(bool live)
{
    if (isLive_ != live) {
        isLive_ = live;
        emit liveStateChanged(isLive_);
    }
}

QString LiveService::findAreaId(const QString &parentName, const QString &subName) const
{
    for (const auto &cat : partitions_) {
        if (cat.name == parentName) {
            for (const auto &sub : cat.subAreas) {
                if (sub.name == subName) {
                    return sub.id;
                }
            }
        }
    }
    return QString();
}

QPair<QString, QString> LiveService::findAreaNamesById(const QString &areaId) const
{
    for (const auto &cat : partitions_) {
        for (const auto &sub : cat.subAreas) {
            if (sub.id == areaId) {
                return {cat.name, sub.name};
            }
        }
    }
    return {};
}

void LiveService::fetchPartitions(PartitionsCallback cb)
{
    api_->getAreaList([this, cb = std::move(cb)](bool ok, const QJsonObject &resp, const QString &err) {
        if (!ok || resp.value("code").toInt(-1) != 0) {
            if (cb) cb(false, partitions_, err.isEmpty() ? resp.value("message").toString(QStringLiteral("获取分区列表失败")) : err);
            return;
        }
        QVector<AreaCategory> parsed;
        const QJsonArray arr = resp.value("data").toArray();
        for (const QJsonValue &val : arr) {
            const QJsonObject p = val.toObject();
            AreaCategory cat;
            cat.name = p.value("name").toString();
            const QJsonArray list = p.value("list").toArray();
            for (const QJsonValue &subVal : list) {
                const QJsonObject s = subVal.toObject();
                AreaSubItem item;
                item.id = s.value("id").toString();
                if (item.id.isEmpty()) {
                    item.id = QString::number(s.value("id").toInteger(0));
                }
                item.name = s.value("name").toString();
                item.pinyin = s.value("pinyin").toString();
                if (!item.name.isEmpty()) {
                    cat.subAreas.push_back(item);
                }
            }
            if (!cat.name.isEmpty()) {
                parsed.push_back(cat);
            }
        }
        partitions_ = parsed;
        if (cb) cb(true, partitions_, QString());
    });
}

void LiveService::syncRoomProfile(RoomProfileCallback cb)
{
    const AccountInfo acc = userService_->currentAccount();
    if (!acc.isValid() || acc.roomId.isEmpty()) {
        if (cb) cb(false, RoomProfile{}, QStringLiteral("请先登录"));
        return;
    }

    api_->getRoomInfo(acc.roomId, [this, acc, cb = std::move(cb)](bool ok, const QJsonObject &infoResp, const QString &err) mutable {
        RoomProfile profile;
        bool hasAnyData = false;

        if (ok && infoResp.value("code").toInt(-1) == 0) {
            const QJsonObject room = infoResp.value("data").toObject();
            profile.title = room.value("title").toString();
            qint64 aid = room.value("area_id").toInteger(0);
            if (aid == 0) aid = room.value("area_v2_id").toInteger(0);
            if (aid > 0) profile.areaId = QString::number(aid);

            profile.parentAreaName = room.value("parent_area_name").toString();
            if (profile.parentAreaName.isEmpty()) profile.parentAreaName = room.value("parent_area_v2_name").toString();

            profile.subAreaName = room.value("area_name").toString();
            if (profile.subAreaName.isEmpty()) profile.subAreaName = room.value("area_v2_name").toString();

            profile.isLive = (room.value("live_status").toInt(0) == 1);
            setLiveState(profile.isLive);
            hasAnyData = true;
        }

        api_->getRoomNews(acc.roomId, acc.uid, [this, profile, hasAnyData, err, cb = std::move(cb)](bool newsOk, const QJsonObject &newsResp, const QString &) mutable {
            if (newsOk && newsResp.value("code").toInt(-1) == 0) {
                profile.announcement = newsResp.value("data").toObject().value("content").toString();
                hasAnyData = true;
            }

            if (!hasAnyData) {
                if (cb) cb(false, profile, err.isEmpty() ? QStringLiteral("同步直播间信息失败") : err);
                return;
            }

            userService_->updateCurrentRoomFields(
                profile.title,
                profile.announcement,
                profile.areaId,
                profile.parentAreaName,
                profile.subAreaName);
            if (cb) cb(true, profile, QString());
        });
    });
}

void LiveService::updateTitle(const QString &title, SimpleCallback cb)
{
    const AccountInfo acc = userService_->currentAccount();
    if (!acc.isValid()) {
        if (cb) cb(false, QStringLiteral("未登录"));
        return;
    }
    api_->updateTitle(acc.roomId, title, acc.csrf, [this, title, cb = std::move(cb)](bool ok, const QJsonObject &resp, const QString &err) {
        if (ok && resp.value("code").toInt(-1) == 0) {
            userService_->updateCurrentRoomFields(title, QString(), QString(), QString(), QString());
            if (cb) cb(true, QStringLiteral("直播标题已更新"));
            return;
        }
        const QString msg = err.isEmpty() ? resp.value("msg").toString(resp.value("message").toString(QStringLiteral("更新标题失败"))) : err;
        if (cb) cb(false, msg);
    });
}

void LiveService::updateAnnouncement(const QString &announcement, SimpleCallback cb)
{
    const AccountInfo acc = userService_->currentAccount();
    if (!acc.isValid()) {
        if (cb) cb(false, QStringLiteral("未登录"));
        return;
    }
    api_->updateAnnouncement(acc.roomId, acc.uid, announcement, acc.csrf, [this, announcement, cb = std::move(cb)](bool ok, const QJsonObject &resp, const QString &err) {
        if (ok && resp.value("code").toInt(-1) == 0) {
            userService_->updateCurrentRoomFields(QString(), announcement, QString(), QString(), QString());
            if (cb) cb(true, QStringLiteral("主播公告已更新"));
            return;
        }
        const QString msg = err.isEmpty() ? resp.value("msg").toString(resp.value("message").toString(QStringLiteral("更新公告失败"))) : err;
        if (cb) cb(false, msg);
    });
}

void LiveService::updateArea(const QString &parentName, const QString &subName, SimpleCallback cb)
{
    const AccountInfo acc = userService_->currentAccount();
    if (!acc.isValid()) {
        if (cb) cb(false, QStringLiteral("未登录"));
        return;
    }
    const QString areaId = findAreaId(parentName, subName);
    if (areaId.isEmpty()) {
        if (cb) cb(false, QStringLiteral("无效分区: %1 - %2").arg(parentName, subName));
        return;
    }
    api_->updateArea(acc.roomId, areaId, acc.csrf, [this, areaId, parentName, subName, cb = std::move(cb)](bool ok, const QJsonObject &resp, const QString &err) {
        if (ok && resp.value("code").toInt(-1) == 0) {
            userService_->updateCurrentRoomFields(QString(), QString(), areaId, parentName, subName);
            if (cb) cb(true, QStringLiteral("直播分区已更新"));
            return;
        }
        const QString msg = err.isEmpty() ? resp.value("msg").toString(resp.value("message").toString(QStringLiteral("更新分区失败"))) : err;
        if (cb) cb(false, msg);
    });
}

void LiveService::startLive(const QString &parentName, const QString &subName, StartLiveCallback cb)
{
    const AccountInfo acc = userService_->currentAccount();
    if (!acc.isValid() || acc.roomId.isEmpty()) {
        StartLiveResult r;
        r.code = -1;
        r.message = QStringLiteral("请先登录");
        if (cb) cb(r);
        return;
    }

    QString areaId = findAreaId(parentName, subName);
    if (areaId.isEmpty()) {
        areaId = acc.lastAreaId.isEmpty() ? QStringLiteral("235") : acc.lastAreaId;
    }

    // Step 1: 获取服务器时间戳
    api_->getServerTimestamp([this, acc, areaId, parentName, subName, cb = std::move(cb)](bool ok1, const QJsonObject &tResp, const QString &err1) mutable {
        if (!ok1 || tResp.value("code").toInt(-1) != 0) {
            StartLiveResult r;
            r.code = -1;
            r.message = err1.isEmpty() ? tResp.value("message").toString(QStringLiteral("获取服务器时间失败")) : err1;
            if (cb) cb(r);
            return;
        }
        const qint64 ts = tResp.value("data").toObject().value("now").toInteger(0);

        // Step 2: 获取直播姬版本信息
        api_->getHomePageLiveVersion(ts, [this, acc, areaId, parentName, subName, ts, cb = std::move(cb)](bool ok2, const QJsonObject &vResp, const QString &err2) mutable {
            if (!ok2 || vResp.value("code").toInt(-1) != 0) {
                StartLiveResult r;
                r.code = -1;
                r.message = err2.isEmpty() ? vResp.value("message").toString(QStringLiteral("获取直播姬版本信息失败")) : err2;
                if (cb) cb(r);
                return;
            }
            const QJsonObject vData = vResp.value("data").toObject();
            const QString build = QString::number(vData.value("build").toInteger(0));
            const QString version = vData.value("curr_version").toString();

            // Step 3: 发起开播请求
            api_->startLive(acc.roomId, areaId, acc.csrf, build, version, ts, [this, acc, areaId, parentName, subName, cb = std::move(cb)](bool ok3, const QJsonObject &resp, const QString &err3) {
                StartLiveResult r;
                if (!ok3) {
                    r.code = -1;
                    r.message = QStringLiteral("开播网络请求失败: %1").arg(err3);
                    if (cb) cb(r);
                    return;
                }

                r.code = resp.value("code").toInt(-1);
                r.message = resp.value("msg").toString(resp.value("message").toString());

                if (r.code == 0) {
                    const QJsonObject data = resp.value("data").toObject();
                    const QJsonObject rtmpObj = data.value("rtmp").toObject();
                    r.rtmp1.addr = rtmpObj.value("addr").toString();
                    r.rtmp1.code = rtmpObj.value("code").toString();

                    const QJsonArray protocols = data.value("protocols").toArray();
                    for (const QJsonValue &pv : protocols) {
                        const QJsonObject p = pv.toObject();
                        const QString proto = p.value("protocol").toString();
                        const QString addr = p.value("addr").toString();
                        const QString code = p.value("code").toString();
                        if (proto == "rtmp" && !addr.isEmpty() && !code.isEmpty() && !r.rtmp2.isValid()) {
                            r.rtmp2.addr = addr;
                            r.rtmp2.code = code;
                        } else if (proto == "srt" && !addr.isEmpty() && !code.isEmpty() && !r.srt.isValid()) {
                            r.srt.addr = addr;
                            r.srt.code = code;
                        }
                    }

                    setLiveState(true);
                    const auto resolvedNames = findAreaNamesById(areaId);
                    const QString finalParent = resolvedNames.first.isEmpty() ? parentName : resolvedNames.first;
                    const QString finalSub = resolvedNames.second.isEmpty() ? subName : resolvedNames.second;
                    userService_->updateCurrentRoomFields(QString(), QString(), areaId, finalParent, finalSub);

                    blog(
                        LOG_INFO,
                        "[OLiveTools] Live started. RTMP-1 addr=%s, code=%s",
                        protocol::maskString(r.rtmp1.addr.toStdString(), 10, 5).c_str(),
                        protocol::maskString(r.rtmp1.code.toStdString(), 5, 5).c_str());
                } else if (r.code == 60024) {
                    r.faceVerifyQrUrl = resp.value("data").toObject().value("qr").toString();
                    blog(LOG_INFO, "[OLiveTools] Start live requires face verification (60024)");
                } else if (r.code == 60043) {
                    r.faceVerifyQrUrl = QString::fromStdString(protocol::buildFaceVerifyUrl60043(acc.uid.toStdString()));
                    blog(LOG_INFO, "[OLiveTools] Start live requires face verification (60043)");
                } else {
                    blog(LOG_WARNING, "[OLiveTools] Start live failed: code=%d msg=%s", r.code, r.message.toUtf8().constData());
                }

                if (cb) cb(r);
            });
        });
    });
}

void LiveService::stopLive(SimpleCallback cb)
{
    const AccountInfo acc = userService_->currentAccount();
    if (!acc.isValid() || acc.roomId.isEmpty()) {
        if (cb) cb(false, QStringLiteral("未登录"));
        return;
    }

    api_->stopLive(acc.roomId, acc.csrf, [this, cb = std::move(cb)](bool ok, const QJsonObject &resp, const QString &err) {
        if (ok && resp.value("code").toInt(-1) == 0) {
            setLiveState(false);
            blog(LOG_INFO, "[OLiveTools] Live stopped successfully");
            if (cb) cb(true, QStringLiteral("直播已停止"));
            return;
        }
        const QString msg = err.isEmpty() ? resp.value("msg").toString(resp.value("message").toString(QStringLiteral("关播失败"))) : err;
        blog(LOG_WARNING, "[OLiveTools] Stop live failed: %s", msg.toUtf8().constData());
        if (cb) cb(false, msg);
    });
}

void LiveService::fetchCoverInfo(CoverInfoCallback cb)
{
    if (!userService_->isLoggedIn()) {
        if (cb) cb(false, CoverInfo{}, QStringLiteral("未登录"));
        return;
    }

    api_->getPreLiveInfo([cb = std::move(cb)](bool ok, const QJsonObject &resp, const QString &err) {
        if (!ok || resp.value("code").toInt(-1) != 0) {
            const QString msg = err.isEmpty() ? resp.value("message").toString(QStringLiteral("获取封面信息失败")) : err;
            if (cb) cb(false, CoverInfo{}, msg);
            return;
        }
        const QJsonObject coverObj = resp.value("data").toObject().value("cover").toObject();
        CoverInfo info;
        info.url = coverObj.value("url").toString();
        info.auditStatus = coverObj.value("auditStatus").toInt(-99);
        info.auditReason = coverObj.value("auditReason").toString();
        info.selectStatus = coverObj.value("selectStatus").toInt(0);
        if (cb) cb(true, info, QString());
    });
}

void LiveService::fetchCoverHistory(CoverHistoryCallback cb)
{
    if (!userService_->isLoggedIn()) {
        if (cb) cb(false, {}, QStringLiteral("未登录"));
        return;
    }

    api_->getCoverHistory([cb = std::move(cb)](bool ok, const QJsonObject &resp, const QString &err) {
        if (!ok || resp.value("code").toInt(-1) != 0) {
            const QString msg = err.isEmpty() ? resp.value("message").toString(QStringLiteral("获取历史封面失败")) : err;
            if (cb) cb(false, {}, msg);
            return;
        }
        QVector<CoverHistoryItem> items;
        const QJsonArray arr = resp.value("data").toObject().value("cover_history").toArray();
        for (const QJsonValue &v : arr) {
            const QJsonObject o = v.toObject();
            CoverHistoryItem item;
            item.coverUrl = o.value("cover_url").toString();
            item.coverId = o.value("cover_id").toInteger(0);
            item.score = o.value("score").toInt(0);
            item.uploadTime = o.value("upload_time").toInteger(0);
            item.inUse = (o.value("use_status").toInt(0) == 1);
            if (!item.coverUrl.isEmpty()) {
                items.push_back(item);
            }
        }
        if (cb) cb(true, items, QString());
    });
}

void LiveService::switchCoverUrl(const QString &coverUrl, SimpleCallback cb)
{
    const AccountInfo acc = userService_->currentAccount();
    if (!acc.isValid() || acc.csrf.isEmpty()) {
        if (cb) cb(false, QStringLiteral("未登录"));
        return;
    }
    if (coverUrl.isEmpty()) {
        if (cb) cb(false, QStringLiteral("封面地址为空"));
        return;
    }

    api_->updatePreLiveCover(coverUrl, acc.csrf, [cb = std::move(cb)](bool ok, const QJsonObject &resp, const QString &err) {
        if (ok && resp.value("code").toInt(-1) == 0) {
            blog(LOG_INFO, "[OLiveTools] Live cover updated successfully");
            if (cb) cb(true, QStringLiteral("封面已更新并提交审核"));
            return;
        }
        const QString msg = err.isEmpty() ? resp.value("message").toString(resp.value("msg").toString(QStringLiteral("更新封面失败"))) : err;
        blog(LOG_WARNING, "[OLiveTools] Update live cover failed: %s", msg.toUtf8().constData());
        if (cb) cb(false, msg);
    });
}

void LiveService::uploadAndSubmitCover(const QByteArray &jpegBytes, SimpleCallback cb)
{
    const AccountInfo acc = userService_->currentAccount();
    if (!acc.isValid() || acc.csrf.isEmpty()) {
        if (cb) cb(false, QStringLiteral("未登录"));
        return;
    }
    if (jpegBytes.isEmpty()) {
        if (cb) cb(false, QStringLiteral("图片数据为空"));
        return;
    }

    api_->uploadLiveCoverImage(jpegBytes, acc.csrf, [this, cb = std::move(cb)](bool ok, const QJsonObject &resp, const QString &err) mutable {
        if (!ok || resp.value("code").toInt(-1) != 0) {
            const QString msg = err.isEmpty() ? resp.value("message").toString(resp.value("msg").toString(QStringLiteral("封面图片上传失败"))) : err;
            blog(LOG_WARNING, "[OLiveTools] Upload cover image failed: %s", msg.toUtf8().constData());
            if (cb) cb(false, msg);
            return;
        }
        const QString bfsUrl = resp.value("data").toObject().value("location").toString();
        if (bfsUrl.isEmpty()) {
            if (cb) cb(false, QStringLiteral("上传成功但未返回封面 URL"));
            return;
        }
        blog(LOG_INFO, "[OLiveTools] Cover image uploaded to BFS, submitting cover...");
        switchCoverUrl(bfsUrl, std::move(cb));
    });
}

} // namespace olivetools
