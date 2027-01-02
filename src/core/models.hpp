#pragma once

#include <QMap>
#include <QMetaType>
#include <QString>
#include <QStringList>
#include <QVector>

namespace olivetools {

enum class StreamProtocol {
    Rtmp1 = 0,
    Rtmp2 = 1,
    Srt = 2,
};

enum class ObsStopBehavior {
    Confirm = 0, // 弹窗二次确认后再关闭 B 站直播间（默认）
    AutoStop = 1, // 自动关闭 B 站直播间
    Manual = 2,   // 不联动，仅手动关播
};

struct AccountInfo {
    QString uid;
    QString uname;
    QString face;
    QString cookie;
    QString roomId;
    QString csrf;
    int level = 0;

    QString lastTitle;
    QString lastAnnouncement;
    QString lastAreaId;
    QString lastParentAreaName;
    QString lastSubAreaName;

    bool isValid() const { return !uid.isEmpty() && !cookie.isEmpty(); }
};

struct RoomProfile {
    QString title;
    QString announcement;
    QString areaId;
    QString parentAreaName;
    QString subAreaName;
    bool isLive = false;
};

struct StreamEndpoint {
    QString addr;
    QString code;

    bool isValid() const { return !addr.isEmpty() && !code.isEmpty(); }
};

struct StartLiveResult {
    int code = -1;
    QString message;
    QString faceVerifyQrUrl; // code == 60024 or 60043
    StreamEndpoint rtmp1;
    StreamEndpoint rtmp2;
    StreamEndpoint srt;

    bool isSuccess() const { return code == 0; }
    bool needsFaceVerify() const { return code == 60024 || code == 60043; }
};

struct AppSettings {
    bool autoApplyObsService = true;
    bool autoStartObsStreaming = false;
    ObsStopBehavior obsStopBehavior = ObsStopBehavior::Confirm;
    StreamProtocol preferredProtocol = StreamProtocol::Rtmp1;
    int stopLiveDelaySeconds = 10; // 推流结束后延迟关播秒数（避免末尾画面截断）
};

struct AreaSubItem {
    QString id;
    QString name;
    QString pinyin;
};

struct AreaCategory {
    QString name;
    QVector<AreaSubItem> subAreas;
};

struct CoverInfo {
    QString url;
    int auditStatus = -99; // 0: 审核中, 1: 已通过, -1: 未通过
    QString auditReason;
    int selectStatus = 0;

    bool isValid() const { return !url.isEmpty(); }
};

struct CoverHistoryItem {
    QString coverUrl;
    qint64 coverId = 0;
    int score = 0;
    qint64 uploadTime = 0;
    bool inUse = false;
};

} // namespace olivetools

Q_DECLARE_METATYPE(olivetools::AccountInfo)
