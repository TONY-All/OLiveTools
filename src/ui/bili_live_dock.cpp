#include "ui/bili_live_dock.hpp"

#include <QHBoxLayout>
#include <QMessageBox>
#include <QPainter>
#include <QPainterPath>
#include <QScrollArea>
#include <QTimer>
#include <QVBoxLayout>

#include "core/auth_service.hpp"
#include "core/bili_api_client.hpp"
#include "core/bili_protocol.hpp"
#include "core/config_store.hpp"
#include "core/live_service.hpp"
#include "core/obs_stream_bridge.hpp"
#include "core/user_service.hpp"
#include "ui/account_dialog.hpp"
#include "ui/face_verify_dialog.hpp"
#include "ui/qr_login_dialog.hpp"
#include "ui/room_settings_dialog.hpp"

namespace olivetools {

namespace {
constexpr int kAvatarSize = 40;

QPixmap makeCircularPixmap(const QPixmap &src, int size)
{
    QPixmap out(size, size);
    out.fill(Qt::transparent);

    QPainter painter(&out);
    painter.setRenderHint(QPainter::Antialiasing, true);
    painter.setRenderHint(QPainter::SmoothPixmapTransform, true);

    QPainterPath path;
    path.addEllipse(0, 0, size, size);
    painter.setClipPath(path);

    if (!src.isNull()) {
        const QPixmap scaled = src.scaled(size, size, Qt::KeepAspectRatioByExpanding, Qt::SmoothTransformation);
        const int x = (size - scaled.width()) / 2;
        const int y = (size - scaled.height()) / 2;
        painter.drawPixmap(x, y, scaled);
    } else {
        painter.fillRect(0, 0, size, size, QColor(80, 84, 92));
        painter.setPen(QColor(210, 214, 220));
        QFont f = painter.font();
        f.setBold(true);
        f.setPointSize(14);
        painter.setFont(f);
        painter.drawText(QRect(0, 0, size, size), Qt::AlignCenter, QStringLiteral("B"));
    }
    return out;
}
} // namespace

BiliLiveDock::BiliLiveDock(const QString &configPath, QWidget *parent)
    : QWidget(parent),
      configStore_(std::make_unique<ConfigStore>(configPath)),
      apiClient_(new BiliApiClient(this)),
      userService_(new UserService(apiClient_, configStore_.get(), this)),
      authService_(new AuthService(apiClient_, userService_, this)),
      liveService_(new LiveService(apiClient_, userService_, this)),
      obsBridge_(new ObsStreamBridge(this)),
      stopDelayTimer_(new QTimer(this))
{
    buildUi();

    stopDelayTimer_->setInterval(1000);
    connect(stopDelayTimer_, &QTimer::timeout, this, [this]() {
        --stopDelayRemainingSec_;
        if (stopDelayRemainingSec_ <= 0) {
            stopDelayTimer_->stop();
            executeStopLiveNow();
        } else {
            updateLiveButtonUi();
            setStatus(QStringLiteral("推流已结束，将在 %1 秒后关闭 B 站直播间（可点击按钮立即关播）").arg(stopDelayRemainingSec_));
        }
    });

    connect(userService_, &UserService::accountChanged, this, [this](const AccountInfo &) {
        lastStreamResult_ = StartLiveResult{};
        loadedAvatarUrl_.clear();
        liveService_->setLiveState(false);
        refreshSummaryUi();
        if (userService_->isLoggedIn()) {
            liveService_->syncRoomProfile([this](bool ok, const RoomProfile &, const QString &err) {
                if (ok) {
                    refreshSummaryUi();
                    setStatus(QStringLiteral("已同步房间信息"));
                } else {
                    setStatus(err, true);
                }
            });
        }
    });

    connect(liveService_, &LiveService::liveStateChanged, this, [this](bool) {
        updateLiveButtonUi();
        refreshSummaryUi();
    });

    connect(obsBridge_, &ObsStreamBridge::obsStreamingStopped, this, &BiliLiveDock::onObsStreamingStopped);
    connect(obsBridge_, &ObsStreamBridge::obsExiting, this, &BiliLiveDock::onObsExiting);

    loadInitialState();
}

BiliLiveDock::~BiliLiveDock() = default;

void BiliLiveDock::changeEvent(QEvent *event)
{
    QWidget::changeEvent(event);
    if (event && (event->type() == QEvent::PaletteChange || event->type() == QEvent::StyleChange)) {
        refreshSummaryUi();
        updateLiveButtonUi();
    }
}

QString BiliLiveDock::mutedTextHex() const
{
    QColor c = palette().color(QPalette::PlaceholderText);
    if (!c.isValid() || c == palette().color(QPalette::WindowText)) {
        c = palette().color(QPalette::WindowText);
        c.setAlphaF(0.65);
    }
    return c.name(QColor::HexArgb);
}

void BiliLiveDock::buildUi()
{
    setAttribute(Qt::WA_StyledBackground, true);
    setMinimumWidth(180);
    setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Expanding);

    auto *outerLayout = new QVBoxLayout(this);
    outerLayout->setContentsMargins(0, 0, 0, 0);

    auto *scrollArea = new QScrollArea(this);
    scrollArea->setWidgetResizable(true);
    scrollArea->setFrameShape(QFrame::NoFrame);
    scrollArea->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    scrollArea->setStyleSheet("QScrollArea { background: transparent; border: none; }");
    scrollArea->viewport()->setAutoFillBackground(false);

    auto *container = new QWidget(scrollArea);
    container->setObjectName("olivetoolsDockContainer");
    container->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    container->setAutoFillBackground(false);
    container->setStyleSheet("#olivetoolsDockContainer { background: transparent; }");

    auto *root = new QVBoxLayout(container);
    root->setContentsMargins(10, 10, 10, 10);
    root->setSpacing(10);

    auto makeDivider = [container]() {
        auto *line = new QFrame(container);
        line->setFrameShape(QFrame::HLine);
        line->setFrameShadow(QFrame::Sunken);
        return line;
    };

    // 1. 顶部账号栏（头像 + 信息 + 状态徽章，无卡片外框）
    auto *accLayout = new QVBoxLayout();
    accLayout->setContentsMargins(0, 0, 0, 0);
    accLayout->setSpacing(8);

    auto *accRow = new QHBoxLayout();
    accRow->setSpacing(8);

    avatarLabel_ = new QLabel(container);
    avatarLabel_->setFixedSize(kAvatarSize, kAvatarSize);
    avatarLabel_->setAlignment(Qt::AlignCenter);
    setAvatarPixmap(QPixmap());

    accountLabel_ = new QLabel(QStringLiteral("未登录"), container);
    accountLabel_->setWordWrap(true);
    accountLabel_->setMinimumWidth(0);
    accountLabel_->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);

    liveBadgeLabel_ = new QLabel(QStringLiteral("未开播"), container);
    liveBadgeLabel_->setAlignment(Qt::AlignCenter);
    liveBadgeLabel_->setSizePolicy(QSizePolicy::Minimum, QSizePolicy::Fixed);

    accRow->addWidget(avatarLabel_, 0, Qt::AlignTop);
    accRow->addWidget(accountLabel_, 1, Qt::AlignVCenter);
    accRow->addWidget(liveBadgeLabel_, 0, Qt::AlignTop);

    loginBtn_ = new QPushButton(QStringLiteral("扫码登录"), container);
    loginBtn_->setMinimumHeight(32);
    connect(loginBtn_, &QPushButton::clicked, this, &BiliLiveDock::onLoginClicked);

    accLayout->addLayout(accRow);
    accLayout->addWidget(loginBtn_);
    root->addLayout(accLayout);

    infoDivider_ = makeDivider();
    root->addWidget(infoDivider_);

    // 2. 当前直播信息摘要（透明扁平排版，与混音器风格一致）
    infoSection_ = new QWidget(container);
    infoSection_->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    infoSection_->setAutoFillBackground(false);
    auto *infoLayout = new QVBoxLayout(infoSection_);
    infoLayout->setContentsMargins(0, 0, 0, 0);
    infoLayout->setSpacing(5);

    auto makeInfoLabel = [this]() {
        auto *lbl = new QLabel(infoSection_);
        lbl->setWordWrap(true);
        lbl->setMinimumWidth(0);
        lbl->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
        return lbl;
    };

    titleValueLabel_ = makeInfoLabel();
    areaValueLabel_ = makeInfoLabel();
    announcementValueLabel_ = makeInfoLabel();
    protocolValueLabel_ = makeInfoLabel();

    infoLayout->addWidget(titleValueLabel_);
    infoLayout->addWidget(areaValueLabel_);
    infoLayout->addWidget(announcementValueLabel_);
    infoLayout->addWidget(protocolValueLabel_);
    root->addWidget(infoSection_);

    root->addWidget(makeDivider());

    // 3. 主操作：开播 / 停播按钮
    toggleLiveBtn_ = new QPushButton(QStringLiteral("▶ 开始直播"), container);
    toggleLiveBtn_->setMinimumHeight(36);
    toggleLiveBtn_->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
    connect(toggleLiveBtn_, &QPushButton::clicked, this, &BiliLiveDock::onToggleLiveClicked);
    root->addWidget(toggleLiveBtn_);

    // 4. 二级设置入口（弹出窗口）
    auto *toolRow = new QHBoxLayout();
    toolRow->setSpacing(6);

    settingsBtn_ = new QPushButton(QStringLiteral("直播设置"), container);
    settingsBtn_->setMinimumWidth(0);
    settingsBtn_->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
    connect(settingsBtn_, &QPushButton::clicked, this, &BiliLiveDock::onOpenSettingsClicked);

    accountMgrBtn_ = new QPushButton(QStringLiteral("账号管理"), container);
    accountMgrBtn_->setMinimumWidth(0);
    accountMgrBtn_->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
    connect(accountMgrBtn_, &QPushButton::clicked, this, &BiliLiveDock::onManageAccountClicked);

    toolRow->addWidget(settingsBtn_, 1);
    toolRow->addWidget(accountMgrBtn_, 1);
    root->addLayout(toolRow);

    // 5. 底部状态提示
    statusLabel_ = new QLabel(QStringLiteral("就绪"), container);
    statusLabel_->setWordWrap(true);
    statusLabel_->setMinimumWidth(0);
    statusLabel_->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    root->addWidget(statusLabel_);
    root->addStretch(1);

    scrollArea->setWidget(container);
    outerLayout->addWidget(scrollArea);
}

void BiliLiveDock::loadInitialState()
{
    userService_->initFromConfig();
    refreshSummaryUi();
    updateLiveButtonUi();

    liveService_->fetchPartitions([this](bool ok, const QVector<AreaCategory> &, const QString &err) {
        if (!ok) {
            setStatus(QStringLiteral("分区加载失败: %1").arg(err), true);
        }
    });

    if (userService_->isLoggedIn()) {
        userService_->refreshCurrentUser([this](bool ok, const AccountInfo &, const QString &err) {
            if (!ok) {
                setStatus(err, true);
                return;
            }
            refreshSummaryUi();
            liveService_->syncRoomProfile([this](bool syncOk, const RoomProfile &, const QString &syncErr) {
                if (syncOk) {
                    refreshSummaryUi();
                    setStatus(QStringLiteral("已同步 B 站房间信息"));
                } else {
                    setStatus(syncErr, true);
                }
            });
        });
    }
}

void BiliLiveDock::setAvatarPixmap(const QPixmap &src)
{
    avatarLabel_->setPixmap(makeCircularPixmap(src, kAvatarSize));
}

void BiliLiveDock::loadAvatarAsync(const QString &faceUrl)
{
    if (faceUrl.isEmpty()) {
        loadedAvatarUrl_.clear();
        setAvatarPixmap(QPixmap());
        return;
    }
    if (faceUrl == loadedAvatarUrl_) {
        return;
    }
    loadedAvatarUrl_ = faceUrl;
    apiClient_->downloadBytes(faceUrl, [this, faceUrl](bool ok, const QByteArray &bytes, const QString &) {
        if (!ok || faceUrl != loadedAvatarUrl_) {
            return;
        }
        QPixmap pm;
        if (pm.loadFromData(bytes)) {
            setAvatarPixmap(pm);
        }
    });
}

QString BiliLiveDock::protocolDisplayName(StreamProtocol proto)
{
    switch (proto) {
    case StreamProtocol::Rtmp2:
        return QStringLiteral("RTMP-2 (备用)");
    case StreamProtocol::Rtmp1:
    default:
        return QStringLiteral("RTMP-1 (默认)");
    }
}

void BiliLiveDock::refreshSummaryUi()
{
    const bool loggedIn = userService_->isLoggedIn();
    const AccountInfo acc = userService_->currentAccount();
    const AppSettings settings = userService_->settings();
    const QString muted = mutedTextHex();

    if (loggedIn) {
        accountLabel_->setText(
            QStringLiteral("<b>%1</b><br/><span style='color:%2;font-size:11px;'>Lv.%3 · 房间 %4</span>")
                .arg(acc.uname.toHtmlEscaped(), muted)
                .arg(acc.level)
                .arg(acc.roomId.toHtmlEscaped()));
        loadAvatarAsync(acc.face);

        const QString titleText = acc.lastTitle.isEmpty() ? QStringLiteral("未设置") : acc.lastTitle;
        titleValueLabel_->setText(QStringLiteral("<span style='color:%1;'>标题:</span> %2").arg(muted, titleText.toHtmlEscaped()));

        QString areaText = QStringLiteral("未设置");
        if (!acc.lastParentAreaName.isEmpty() || !acc.lastSubAreaName.isEmpty()) {
            areaText = QStringLiteral("%1 · %2").arg(acc.lastParentAreaName, acc.lastSubAreaName);
        }
        areaValueLabel_->setText(QStringLiteral("<span style='color:%1;'>分区:</span> %2").arg(muted, areaText.toHtmlEscaped()));

        const QString annText = acc.lastAnnouncement.isEmpty() ? QStringLiteral("无") : acc.lastAnnouncement;
        announcementValueLabel_->setText(QStringLiteral("<span style='color:%1;'>公告:</span> %2").arg(muted, annText.toHtmlEscaped()));

        QString protoText = protocolDisplayName(settings.preferredProtocol);
        if (lastStreamResult_.isSuccess()) {
            protoText += QStringLiteral("（已获取推流码）");
        }
        protocolValueLabel_->setText(QStringLiteral("<span style='color:%1;'>线路:</span> %2").arg(muted, protoText.toHtmlEscaped()));
    } else {
        accountLabel_->setText(QStringLiteral("未登录<br/><span style='color:%1;font-size:11px;'>请扫码登录 B 站账号</span>").arg(muted));
        loadAvatarAsync(QString());
    }

    if (liveService_->isLive()) {
        liveBadgeLabel_->setText(QStringLiteral("直播中"));
        liveBadgeLabel_->setStyleSheet("background: #c0392b; color: #ffffff; border-radius: 4px; padding: 2px 6px; font-weight: bold; font-size: 11px;");
    } else {
        liveBadgeLabel_->setText(QStringLiteral("未开播"));
        liveBadgeLabel_->setStyleSheet(QStringLiteral("background: %1; color: %2; border-radius: 4px; padding: 2px 6px; font-size: 11px;")
                                           .arg(palette().color(QPalette::Button).name(), muted));
    }

    loginBtn_->setVisible(!loggedIn);
    infoDivider_->setVisible(loggedIn);
    infoSection_->setVisible(loggedIn);
    settingsBtn_->setEnabled(loggedIn && !busy_);
    settingsBtn_->setVisible(loggedIn);
    accountMgrBtn_->setVisible(loggedIn || !userService_->allAccounts().isEmpty());
    toggleLiveBtn_->setEnabled(loggedIn && !busy_);
}

void BiliLiveDock::updateLiveButtonUi()
{
    if (stopDelayTimer_ && stopDelayTimer_->isActive() && stopDelayRemainingSec_ > 0) {
        toggleLiveBtn_->setText(QStringLiteral("⏹ 立即关播 (%1s)").arg(stopDelayRemainingSec_));
        toggleLiveBtn_->setStyleSheet("QPushButton { background-color: #c96f1e; color: #ffffff; font-weight: bold; }");
    } else if (liveService_->isLive()) {
        toggleLiveBtn_->setText(QStringLiteral("⏹ 停止直播"));
        toggleLiveBtn_->setStyleSheet("QPushButton { background-color: #c0392b; color: #ffffff; font-weight: bold; }");
    } else {
        toggleLiveBtn_->setText(QStringLiteral("▶ 开始直播"));
        const QString accent = palette().color(QPalette::Highlight).name();
        const QString accentText = palette().color(QPalette::HighlightedText).name();
        toggleLiveBtn_->setStyleSheet(
            QStringLiteral("QPushButton { background-color: %1; color: %2; font-weight: bold; }").arg(accent, accentText));
    }
}

void BiliLiveDock::setBusy(bool busy)
{
    busy_ = busy;
    const bool loggedIn = userService_->isLoggedIn();
    settingsBtn_->setEnabled(loggedIn && !busy_);
    toggleLiveBtn_->setEnabled(loggedIn && !busy_);
}

void BiliLiveDock::setStatus(const QString &text, bool isError)
{
    statusLabel_->setText(text);
    if (isError) {
        statusLabel_->setStyleSheet("color: #e06c75; font-size: 11px;");
    } else {
        statusLabel_->setStyleSheet(QStringLiteral("color: %1; font-size: 11px;").arg(mutedTextHex()));
    }
}

StreamEndpoint BiliLiveDock::selectEndpointForProtocol(
    StreamProtocol proto,
    StreamProtocol *actualProtoOut,
    bool *fellBackFromProprietarySrt) const
{
    if (fellBackFromProprietarySrt) *fellBackFromProprietarySrt = false;

    StreamEndpoint ep;
    switch (proto) {
    case StreamProtocol::Rtmp2:
        ep = lastStreamResult_.rtmp2;
        break;
    case StreamProtocol::Srt:
        if (lastStreamResult_.srt.isValid() && protocol::isStandardSrtUrl(lastStreamResult_.srt.addr.toStdString())) {
            ep = lastStreamResult_.srt;
        } else if (lastStreamResult_.srt.isValid() && fellBackFromProprietarySrt) {
            *fellBackFromProprietarySrt = true;
        }
        break;
    case StreamProtocol::Rtmp1:
    default:
        ep = lastStreamResult_.rtmp1;
        break;
    }
    if (ep.isValid()) {
        if (actualProtoOut) *actualProtoOut = proto;
        return ep;
    }
    if (actualProtoOut) *actualProtoOut = StreamProtocol::Rtmp1;
    return lastStreamResult_.rtmp1;
}

void BiliLiveDock::onLoginClicked()
{
    QrLoginDialog dlg(authService_, this);
    if (dlg.exec() == QDialog::Accepted) {
        setStatus(QStringLiteral("登录成功: %1").arg(dlg.loggedInAccount().uname));
    }
}

void BiliLiveDock::onManageAccountClicked()
{
    AccountDialog dlg(userService_, authService_, this);
    dlg.exec();
    refreshSummaryUi();
}

void BiliLiveDock::onOpenSettingsClicked()
{
    if (!userService_->isLoggedIn()) return;
    RoomSettingsDialog dlg(userService_, liveService_, obsBridge_, lastStreamResult_, this);
    connect(&dlg, &RoomSettingsDialog::profileOrSettingsUpdated, this, &BiliLiveDock::refreshSummaryUi);
    dlg.exec();
    refreshSummaryUi();
}

void BiliLiveDock::cancelPendingStopDelay()
{
    if (stopDelayTimer_ && stopDelayTimer_->isActive()) {
        stopDelayTimer_->stop();
    }
    stopDelayRemainingSec_ = 0;
    updateLiveButtonUi();
}

void BiliLiveDock::scheduleDelayedStopLive(int delaySeconds)
{
    if (delaySeconds <= 0) {
        executeStopLiveNow();
        return;
    }
    stopDelayRemainingSec_ = delaySeconds;
    stopDelayTimer_->start();
    updateLiveButtonUi();
    setStatus(QStringLiteral("推流已结束，将在 %1 秒后关闭 B 站直播间（可点击按钮立即关播）").arg(stopDelayRemainingSec_));
}

void BiliLiveDock::executeStopLiveNow()
{
    cancelPendingStopDelay();
    setBusy(true);
    setStatus(QStringLiteral("正在关闭 B 站直播间..."));
    liveService_->stopLive([this](bool ok, const QString &msg) {
        stoppingViaPlugin_ = false;
        setBusy(false);
        if (ok) {
            lastStreamResult_ = StartLiveResult{};
            refreshSummaryUi();
        }
        setStatus(msg, !ok);
    });
}

void BiliLiveDock::onToggleLiveClicked()
{
    // 若正在关播倒计时中，再次点击则立即关播
    if (stopDelayTimer_ && stopDelayTimer_->isActive()) {
        executeStopLiveNow();
        return;
    }

    if (liveService_->isLive()) {
        if (obsBridge_->isObsStreaming()) {
            stoppingViaPlugin_ = true;
            obsBridge_->stopObsStreaming();
            const int delaySec = userService_->settings().stopLiveDelaySeconds;
            scheduleDelayedStopLive(delaySec);
        } else {
            executeStopLiveNow();
        }
        return;
    }

    performStartLiveFlow();
}

void BiliLiveDock::performStartLiveFlow()
{
    const AccountInfo acc = userService_->currentAccount();
    if (!acc.isValid()) return;

    setBusy(true);
    const QString title = acc.lastTitle.trimmed();
    const QString announcement = acc.lastAnnouncement.trimmed();
    const QString pName = acc.lastParentAreaName;
    const QString sName = acc.lastSubAreaName;

    auto doStartLive = [this, pName, sName]() {
        setStatus(QStringLiteral("正在请求 B 站开播与推流码..."));
        liveService_->startLive(pName, sName, [this](const StartLiveResult &res) {
            setBusy(false);
            if (res.isSuccess()) {
                lastStreamResult_ = res;
                refreshSummaryUi();

                const AppSettings s = userService_->settings();
                QString statusMsg = QStringLiteral("开播成功！已获取推流码");
                if (s.autoApplyObsService) {
                    StreamProtocol appliedProto = s.preferredProtocol;
                    bool fellBackFromSrt = false;
                    const StreamEndpoint ep = selectEndpointForProtocol(s.preferredProtocol, &appliedProto, &fellBackFromSrt);
                    QString applyErr;
                    if (obsBridge_->applyStreamEndpoint(appliedProto, ep, &applyErr)) {
                        statusMsg += fellBackFromSrt
                                         ? QStringLiteral("（SRT 为私有 rtmpsrt://，已自动回退 RTMP-1 写入 OBS）")
                                         : QStringLiteral("并写入 OBS 推流设置");
                        if (s.autoStartObsStreaming) {
                            obsBridge_->startObsStreaming();
                            statusMsg += QStringLiteral("，已启动 OBS 推流");
                        }
                    } else {
                        statusMsg += QStringLiteral("（写入 OBS 失败: %1）").arg(applyErr);
                    }
                }
                setStatus(statusMsg);
            } else if (res.needsFaceVerify()) {
                setStatus(QStringLiteral("需要人脸认证（%1）").arg(res.code));
                FaceVerifyDialog dlg(res.faceVerifyQrUrl, this);
                if (dlg.exec() == QDialog::Accepted) {
                    performStartLiveFlow();
                }
            } else {
                setStatus(QStringLiteral("开播失败: %1").arg(res.message), true);
                QMessageBox::warning(this, QStringLiteral("开播失败"), res.message);
            }
        });
    };

    auto doAnnouncementThenStart = [this, announcement, doStartLive]() {
        setStatus(QStringLiteral("正在同步主播公告..."));
        liveService_->updateAnnouncement(announcement, [this, doStartLive](bool ok, const QString &msg) {
            if (!ok) {
                setStatus(QStringLiteral("公告同步失败（继续开播）: %1").arg(msg), true);
            }
            QTimer::singleShot(150, this, doStartLive);
        });
    };

    if (!title.isEmpty()) {
        setStatus(QStringLiteral("正在同步直播标题..."));
        liveService_->updateTitle(title, [this, doAnnouncementThenStart](bool ok, const QString &msg) {
            if (!ok) {
                setBusy(false);
                setStatus(QStringLiteral("标题更新失败: %1").arg(msg), true);
                return;
            }
            QTimer::singleShot(150, this, doAnnouncementThenStart);
        });
    } else {
        doAnnouncementThenStart();
    }
}

void BiliLiveDock::onObsStreamingStopped()
{
    if (stoppingViaPlugin_ || !liveService_->isLive()) {
        return;
    }

    const ObsStopBehavior behavior = userService_->settings().obsStopBehavior;
    if (behavior == ObsStopBehavior::Manual) {
        setStatus(QStringLiteral("OBS 已停止推流（B 站直播间仍在开播状态）"));
        return;
    }

    if (behavior == ObsStopBehavior::Confirm) {
        const auto ret = QMessageBox::question(
            this,
            QStringLiteral("关闭 B 站直播间"),
            QStringLiteral("检测到 OBS 已停止推流，是否同步关闭 B 站直播间？"),
            QMessageBox::Yes | QMessageBox::No,
            QMessageBox::Yes);
        if (ret != QMessageBox::Yes) {
            return;
        }
    }

    const int delaySec = userService_->settings().stopLiveDelaySeconds;
    scheduleDelayedStopLive(delaySec);
}

void BiliLiveDock::onObsExiting()
{
    cancelPendingStopDelay();
    if (liveService_->isLive()) {
        liveService_->stopLive(nullptr);
    }
    configStore_->save();
}

} // namespace olivetools
