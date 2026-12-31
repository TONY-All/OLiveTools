#include "ui/bili_live_dock.hpp"

#include <QApplication>
#include <QClipboard>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QMessageBox>
#include <QScrollArea>
#include <QTimer>
#include <QVBoxLayout>

#include "core/auth_service.hpp"
#include "core/bili_api_client.hpp"
#include "core/config_store.hpp"
#include "core/live_service.hpp"
#include "core/obs_stream_bridge.hpp"
#include "core/user_service.hpp"
#include "ui/account_dialog.hpp"
#include "ui/face_verify_dialog.hpp"
#include "ui/qr_login_dialog.hpp"

namespace olivetools {

BiliLiveDock::BiliLiveDock(const QString &configPath, QWidget *parent)
    : QWidget(parent),
      configStore_(std::make_unique<ConfigStore>(configPath)),
      apiClient_(new BiliApiClient(this)),
      userService_(new UserService(apiClient_, configStore_.get(), this)),
      authService_(new AuthService(apiClient_, userService_, this)),
      liveService_(new LiveService(apiClient_, userService_, this)),
      obsBridge_(new ObsStreamBridge(this))
{
    buildUi();

    connect(userService_, &UserService::accountChanged, this, [this](const AccountInfo &) {
        lastStreamResult_ = StartLiveResult{};
        liveService_->setLiveState(false);
        refreshAccountUi();
        refreshStreamUi();
        if (userService_->isLoggedIn()) {
            onSyncRoomProfileClicked();
        }
    });

    connect(liveService_, &LiveService::liveStateChanged, this, [this](bool) {
        updateLiveButtonUi();
        refreshAccountUi();
    });

    connect(obsBridge_, &ObsStreamBridge::obsStreamingStopped, this, &BiliLiveDock::onObsStreamingStopped);
    connect(obsBridge_, &ObsStreamBridge::obsExiting, this, &BiliLiveDock::onObsExiting);

    loadInitialState();
}

BiliLiveDock::~BiliLiveDock() = default;

void BiliLiveDock::buildUi()
{
    auto *outerLayout = new QVBoxLayout(this);
    outerLayout->setContentsMargins(0, 0, 0, 0);

    auto *scrollArea = new QScrollArea(this);
    scrollArea->setWidgetResizable(true);
    scrollArea->setFrameShape(QFrame::NoFrame);

    auto *container = new QWidget(scrollArea);
    auto *root = new QVBoxLayout(container);
    root->setContentsMargins(8, 8, 8, 8);
    root->setSpacing(8);

    // 1. 顶部账号栏
    auto *accGroup = new QGroupBox(QStringLiteral("B站账号"), container);
    auto *accLayout = new QVBoxLayout(accGroup);
    accLayout->setSpacing(6);

    auto *accTopRow = new QHBoxLayout();
    accountLabel_ = new QLabel(QStringLiteral("未登录"), accGroup);
    accountLabel_->setWordWrap(true);
    liveBadgeLabel_ = new QLabel(QStringLiteral("未开播"), accGroup);
    liveBadgeLabel_->setAlignment(Qt::AlignCenter);
    liveBadgeLabel_->setFixedWidth(56);
    accTopRow->addWidget(accountLabel_, 1);
    accTopRow->addWidget(liveBadgeLabel_);

    auto *accBtnRow = new QHBoxLayout();
    loginBtn_ = new QPushButton(QStringLiteral("扫码登录"), accGroup);
    accountMgrBtn_ = new QPushButton(QStringLiteral("切换 / 管理账号"), accGroup);
    connect(loginBtn_, &QPushButton::clicked, this, &BiliLiveDock::onLoginClicked);
    connect(accountMgrBtn_, &QPushButton::clicked, this, &BiliLiveDock::onManageAccountClicked);
    accBtnRow->addWidget(loginBtn_);
    accBtnRow->addWidget(accountMgrBtn_);

    accLayout->addLayout(accTopRow);
    accLayout->addLayout(accBtnRow);
    root->addWidget(accGroup);

    // 2. 直播间配置区
    roomGroup_ = new QGroupBox(QStringLiteral("直播间配置"), container);
    auto *roomLayout = new QVBoxLayout(roomGroup_);
    roomLayout->setSpacing(6);

    auto *titleRow = new QHBoxLayout();
    titleEdit_ = new QLineEdit(roomGroup_);
    titleEdit_->setPlaceholderText(QStringLiteral("输入直播标题..."));
    updateTitleBtn_ = new QPushButton(QStringLiteral("更新"), roomGroup_);
    updateTitleBtn_->setFixedWidth(52);
    connect(updateTitleBtn_, &QPushButton::clicked, this, &BiliLiveDock::onUpdateTitleClicked);
    titleRow->addWidget(titleEdit_, 1);
    titleRow->addWidget(updateTitleBtn_);

    auto *annRow = new QHBoxLayout();
    announcementEdit_ = new QLineEdit(roomGroup_);
    announcementEdit_->setMaxLength(60);
    announcementEdit_->setPlaceholderText(QStringLiteral("主播公告（最多60字，留空隐藏）"));
    updateAnnouncementBtn_ = new QPushButton(QStringLiteral("更新"), roomGroup_);
    updateAnnouncementBtn_->setFixedWidth(52);
    connect(updateAnnouncementBtn_, &QPushButton::clicked, this, &BiliLiveDock::onUpdateAnnouncementClicked);
    annRow->addWidget(announcementEdit_, 1);
    annRow->addWidget(updateAnnouncementBtn_);

    auto *areaRow = new QHBoxLayout();
    parentAreaCombo_ = new QComboBox(roomGroup_);
    subAreaCombo_ = new QComboBox(roomGroup_);
    updateAreaBtn_ = new QPushButton(QStringLiteral("更新"), roomGroup_);
    updateAreaBtn_->setFixedWidth(52);
    connect(parentAreaCombo_, QOverload<int>::of(&QComboBox::currentIndexChanged), this, &BiliLiveDock::onParentAreaChanged);
    connect(updateAreaBtn_, &QPushButton::clicked, this, &BiliLiveDock::onUpdateAreaClicked);
    areaRow->addWidget(parentAreaCombo_, 1);
    areaRow->addWidget(subAreaCombo_, 1);
    areaRow->addWidget(updateAreaBtn_);

    syncProfileBtn_ = new QPushButton(QStringLiteral("从 B 站同步房间信息"), roomGroup_);
    connect(syncProfileBtn_, &QPushButton::clicked, this, &BiliLiveDock::onSyncRoomProfileClicked);

    roomLayout->addWidget(new QLabel(QStringLiteral("直播标题"), roomGroup_));
    roomLayout->addLayout(titleRow);
    roomLayout->addWidget(new QLabel(QStringLiteral("主播公告"), roomGroup_));
    roomLayout->addLayout(annRow);
    roomLayout->addWidget(new QLabel(QStringLiteral("直播分区"), roomGroup_));
    roomLayout->addLayout(areaRow);
    roomLayout->addWidget(syncProfileBtn_);
    root->addWidget(roomGroup_);

    // 3. OBS 联动设置
    linkageGroup_ = new QGroupBox(QStringLiteral("OBS 联动设置"), container);
    auto *linkLayout = new QVBoxLayout(linkageGroup_);
    linkLayout->setSpacing(6);

    autoApplyObsCheck_ = new QCheckBox(QStringLiteral("开播时自动写入 OBS 推流设置"), linkageGroup_);
    autoStartObsCheck_ = new QCheckBox(QStringLiteral("开播后自动开始 OBS 推流"), linkageGroup_);

    auto *stopRow = new QHBoxLayout();
    stopRow->addWidget(new QLabel(QStringLiteral("OBS 停播时:"), linkageGroup_));
    obsStopBehaviorCombo_ = new QComboBox(linkageGroup_);
    obsStopBehaviorCombo_->addItem(QStringLiteral("弹窗确认后关播"), static_cast<int>(ObsStopBehavior::Confirm));
    obsStopBehaviorCombo_->addItem(QStringLiteral("自动关闭 B 站直播间"), static_cast<int>(ObsStopBehavior::AutoStop));
    obsStopBehaviorCombo_->addItem(QStringLiteral("不联动（仅手动关播）"), static_cast<int>(ObsStopBehavior::Manual));
    stopRow->addWidget(obsStopBehaviorCombo_, 1);

    connect(autoApplyObsCheck_, &QCheckBox::toggled, this, &BiliLiveDock::onSettingsChanged);
    connect(autoStartObsCheck_, &QCheckBox::toggled, this, &BiliLiveDock::onSettingsChanged);
    connect(obsStopBehaviorCombo_, QOverload<int>::of(&QComboBox::currentIndexChanged), this, &BiliLiveDock::onSettingsChanged);

    linkLayout->addWidget(autoApplyObsCheck_);
    linkLayout->addWidget(autoStartObsCheck_);
    linkLayout->addLayout(stopRow);
    root->addWidget(linkageGroup_);

    // 4. 主操作按钮
    toggleLiveBtn_ = new QPushButton(QStringLiteral("开始直播"), container);
    toggleLiveBtn_->setMinimumHeight(38);
    connect(toggleLiveBtn_, &QPushButton::clicked, this, &BiliLiveDock::onToggleLiveClicked);
    root->addWidget(toggleLiveBtn_);

    // 5. 推流码信息区
    streamGroup_ = new QGroupBox(QStringLiteral("推流码信息"), container);
    auto *streamLayout = new QVBoxLayout(streamGroup_);
    streamLayout->setSpacing(6);

    auto *protoRow = new QHBoxLayout();
    protoRow->addWidget(new QLabel(QStringLiteral("推流协议:"), streamGroup_));
    protocolCombo_ = new QComboBox(streamGroup_);
    protocolCombo_->addItem(QStringLiteral("RTMP-1 (默认)"), static_cast<int>(StreamProtocol::Rtmp1));
    protocolCombo_->addItem(QStringLiteral("RTMP-2 (备用)"), static_cast<int>(StreamProtocol::Rtmp2));
    protocolCombo_->addItem(QStringLiteral("SRT (低延迟)"), static_cast<int>(StreamProtocol::Srt));
    connect(protocolCombo_, QOverload<int>::of(&QComboBox::currentIndexChanged), this, &BiliLiveDock::onProtocolChanged);
    protoRow->addWidget(protocolCombo_, 1);

    auto *serverRow = new QHBoxLayout();
    serverEdit_ = new QLineEdit(streamGroup_);
    serverEdit_->setReadOnly(true);
    copyServerBtn_ = new QPushButton(QStringLiteral("复制"), streamGroup_);
    copyServerBtn_->setFixedWidth(52);
    connect(copyServerBtn_, &QPushButton::clicked, this, &BiliLiveDock::onCopyServerClicked);
    serverRow->addWidget(serverEdit_, 1);
    serverRow->addWidget(copyServerBtn_);

    auto *keyRow = new QHBoxLayout();
    keyEdit_ = new QLineEdit(streamGroup_);
    keyEdit_->setReadOnly(true);
    keyEdit_->setEchoMode(QLineEdit::Password);
    toggleKeyBtn_ = new QPushButton(QStringLiteral("显示"), streamGroup_);
    toggleKeyBtn_->setFixedWidth(48);
    copyKeyBtn_ = new QPushButton(QStringLiteral("复制"), streamGroup_);
    copyKeyBtn_->setFixedWidth(52);
    connect(toggleKeyBtn_, &QPushButton::clicked, this, &BiliLiveDock::onToggleKeyVisibilityClicked);
    connect(copyKeyBtn_, &QPushButton::clicked, this, &BiliLiveDock::onCopyKeyClicked);
    keyRow->addWidget(keyEdit_, 1);
    keyRow->addWidget(toggleKeyBtn_);
    keyRow->addWidget(copyKeyBtn_);

    applyObsBtn_ = new QPushButton(QStringLiteral("应用当前协议到 OBS 推流设置"), streamGroup_);
    connect(applyObsBtn_, &QPushButton::clicked, this, &BiliLiveDock::onApplyToObsClicked);

    streamLayout->addLayout(protoRow);
    streamLayout->addWidget(new QLabel(QStringLiteral("服务器地址"), streamGroup_));
    streamLayout->addLayout(serverRow);
    streamLayout->addWidget(new QLabel(QStringLiteral("推流码"), streamGroup_));
    streamLayout->addLayout(keyRow);
    streamLayout->addWidget(applyObsBtn_);
    root->addWidget(streamGroup_);

    // 6. 底部状态提示
    statusLabel_ = new QLabel(QStringLiteral("就绪"), container);
    statusLabel_->setWordWrap(true);
    statusLabel_->setStyleSheet("color: #888888; font-size: 11px;");
    root->addWidget(statusLabel_);
    root->addStretch(1);

    scrollArea->setWidget(container);
    outerLayout->addWidget(scrollArea);
}

void BiliLiveDock::loadInitialState()
{
    userService_->initFromConfig();

    const AppSettings s = userService_->settings();
    autoApplyObsCheck_->blockSignals(true);
    autoStartObsCheck_->blockSignals(true);
    obsStopBehaviorCombo_->blockSignals(true);
    protocolCombo_->blockSignals(true);

    autoApplyObsCheck_->setChecked(s.autoApplyObsService);
    autoStartObsCheck_->setChecked(s.autoStartObsStreaming);
    obsStopBehaviorCombo_->setCurrentIndex(obsStopBehaviorCombo_->findData(static_cast<int>(s.obsStopBehavior)));
    protocolCombo_->setCurrentIndex(protocolCombo_->findData(static_cast<int>(s.preferredProtocol)));

    autoApplyObsCheck_->blockSignals(false);
    autoStartObsCheck_->blockSignals(false);
    obsStopBehaviorCombo_->blockSignals(false);
    protocolCombo_->blockSignals(false);

    refreshAccountUi();
    refreshStreamUi();
    updateLiveButtonUi();

    liveService_->fetchPartitions([this](bool ok, const QVector<AreaCategory> &, const QString &err) {
        if (!ok) {
            setStatus(QStringLiteral("分区加载失败: %1").arg(err), true);
            return;
        }
        const AccountInfo acc = userService_->currentAccount();
        refreshPartitionsUi(acc.lastParentAreaName, acc.lastSubAreaName);
    });

    if (userService_->isLoggedIn()) {
        userService_->refreshCurrentUser([this](bool ok, const AccountInfo &, const QString &err) {
            if (!ok) {
                setStatus(err, true);
                return;
            }
            refreshAccountUi();
            onSyncRoomProfileClicked();
        });
    }
}

void BiliLiveDock::refreshAccountUi()
{
    const bool loggedIn = userService_->isLoggedIn();
    const AccountInfo acc = userService_->currentAccount();

    if (loggedIn) {
        accountLabel_->setText(QStringLiteral("<b>%1</b> (Lv.%2)<br/>房间号: %3").arg(acc.uname).arg(acc.level).arg(acc.roomId));
        titleEdit_->setText(acc.lastTitle);
        announcementEdit_->setText(acc.lastAnnouncement);
        refreshPartitionsUi(acc.lastParentAreaName, acc.lastSubAreaName);
    } else {
        accountLabel_->setText(QStringLiteral("未登录，请点击下方扫码登录"));
        titleEdit_->clear();
        announcementEdit_->clear();
    }

    if (liveService_->isLive()) {
        liveBadgeLabel_->setText(QStringLiteral("直播中"));
        liveBadgeLabel_->setStyleSheet("background: #d9534f; color: white; border-radius: 4px; padding: 2px 4px; font-weight: bold;");
    } else {
        liveBadgeLabel_->setText(QStringLiteral("未开播"));
        liveBadgeLabel_->setStyleSheet("background: #555555; color: #dddddd; border-radius: 4px; padding: 2px 4px;");
    }

    roomGroup_->setEnabled(loggedIn && !busy_);
    toggleLiveBtn_->setEnabled(loggedIn && !busy_);
    loginBtn_->setVisible(!loggedIn);
    accountMgrBtn_->setVisible(loggedIn || !userService_->allAccounts().isEmpty());
}

void BiliLiveDock::refreshPartitionsUi(const QString &selectParent, const QString &selectSub)
{
    const auto &cats = liveService_->cachedPartitions();
    if (cats.isEmpty()) return;

    parentAreaCombo_->blockSignals(true);
    parentAreaCombo_->clear();
    for (const auto &cat : cats) {
        parentAreaCombo_->addItem(cat.name);
    }
    int pIdx = selectParent.isEmpty() ? 0 : parentAreaCombo_->findText(selectParent);
    if (pIdx < 0) pIdx = 0;
    parentAreaCombo_->setCurrentIndex(pIdx);
    parentAreaCombo_->blockSignals(false);

    onParentAreaChanged(pIdx);
    if (!selectSub.isEmpty()) {
        const int sIdx = subAreaCombo_->findText(selectSub);
        if (sIdx >= 0) {
            subAreaCombo_->setCurrentIndex(sIdx);
        }
    }
}

void BiliLiveDock::onParentAreaChanged(int index)
{
    subAreaCombo_->clear();
    const auto &cats = liveService_->cachedPartitions();
    if (index < 0 || index >= cats.size()) return;
    for (const auto &sub : cats[index].subAreas) {
        subAreaCombo_->addItem(sub.name, sub.id);
    }
}

void BiliLiveDock::refreshStreamUi()
{
    const bool hasStream = lastStreamResult_.isSuccess();
    streamGroup_->setVisible(hasStream);
    if (!hasStream) return;

    const StreamEndpoint ep = currentSelectedEndpoint();
    serverEdit_->setText(ep.addr.isEmpty() ? QStringLiteral("当前协议无可用地址") : ep.addr);
    keyEdit_->setText(ep.code);
    copyServerBtn_->setEnabled(!ep.addr.isEmpty());
    copyKeyBtn_->setEnabled(!ep.code.isEmpty());
    applyObsBtn_->setEnabled(ep.isValid());
}

void BiliLiveDock::updateLiveButtonUi()
{
    if (liveService_->isLive()) {
        toggleLiveBtn_->setText(QStringLiteral("⏹ 停止直播"));
        toggleLiveBtn_->setStyleSheet("QPushButton { background-color: #d9534f; color: white; font-weight: bold; border-radius: 4px; }");
    } else {
        toggleLiveBtn_->setText(QStringLiteral("▶ 开始直播"));
        toggleLiveBtn_->setStyleSheet("QPushButton { background-color: #00aeec; color: white; font-weight: bold; border-radius: 4px; }");
    }
}

void BiliLiveDock::setBusy(bool busy)
{
    busy_ = busy;
    const bool loggedIn = userService_->isLoggedIn();
    roomGroup_->setEnabled(loggedIn && !busy_);
    toggleLiveBtn_->setEnabled(loggedIn && !busy_);
}

void BiliLiveDock::setStatus(const QString &text, bool isError)
{
    statusLabel_->setText(text);
    statusLabel_->setStyleSheet(isError ? "color: #ff6b6b; font-size: 11px;" : "color: #888888; font-size: 11px;");
}

StreamEndpoint BiliLiveDock::currentSelectedEndpoint() const
{
    const auto proto = static_cast<StreamProtocol>(protocolCombo_->currentData().toInt());
    switch (proto) {
    case StreamProtocol::Rtmp2:
        return lastStreamResult_.rtmp2;
    case StreamProtocol::Srt:
        return lastStreamResult_.srt;
    case StreamProtocol::Rtmp1:
    default:
        return lastStreamResult_.rtmp1;
    }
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
}

void BiliLiveDock::onSyncRoomProfileClicked()
{
    if (!userService_->isLoggedIn()) return;
    setStatus(QStringLiteral("正在同步房间信息..."));
    liveService_->syncRoomProfile([this](bool ok, const RoomProfile &profile, const QString &err) {
        if (!ok) {
            setStatus(err, true);
            return;
        }
        titleEdit_->setText(profile.title);
        announcementEdit_->setText(profile.announcement);
        if (!profile.parentAreaName.isEmpty()) {
            refreshPartitionsUi(profile.parentAreaName, profile.subAreaName);
        }
        setStatus(QStringLiteral("已同步 B 站房间标题、公告与分区"));
    });
}

void BiliLiveDock::onUpdateTitleClicked()
{
    const QString title = titleEdit_->text().trimmed();
    if (title.isEmpty()) {
        setStatus(QStringLiteral("直播标题不能为空"), true);
        return;
    }
    setStatus(QStringLiteral("正在更新标题..."));
    liveService_->updateTitle(title, [this](bool ok, const QString &msg) {
        setStatus(msg, !ok);
    });
}

void BiliLiveDock::onUpdateAnnouncementClicked()
{
    setStatus(QStringLiteral("正在更新主播公告..."));
    liveService_->updateAnnouncement(announcementEdit_->text().trimmed(), [this](bool ok, const QString &msg) {
        setStatus(msg, !ok);
    });
}

void BiliLiveDock::onUpdateAreaClicked()
{
    const QString pName = parentAreaCombo_->currentText();
    const QString sName = subAreaCombo_->currentText();
    if (pName.isEmpty() || sName.isEmpty()) {
        setStatus(QStringLiteral("请先选择完整的主/子分区"), true);
        return;
    }
    setStatus(QStringLiteral("正在更新分区..."));
    liveService_->updateArea(pName, sName, [this](bool ok, const QString &msg) {
        setStatus(msg, !ok);
    });
}

void BiliLiveDock::onToggleLiveClicked()
{
    if (liveService_->isLive()) {
        setBusy(true);
        setStatus(QStringLiteral("正在关闭 B 站直播间..."));
        stoppingViaPlugin_ = true;
        if (obsBridge_->isObsStreaming()) {
            obsBridge_->stopObsStreaming();
        }
        liveService_->stopLive([this](bool ok, const QString &msg) {
            stoppingViaPlugin_ = false;
            setBusy(false);
            if (ok) {
                lastStreamResult_ = StartLiveResult{};
                refreshStreamUi();
            }
            setStatus(msg, !ok);
        });
        return;
    }

    performStartLiveFlow();
}

void BiliLiveDock::performStartLiveFlow()
{
    setBusy(true);
    const QString title = titleEdit_->text().trimmed();
    const QString announcement = announcementEdit_->text().trimmed();
    const QString pName = parentAreaCombo_->currentText();
    const QString sName = subAreaCombo_->currentText();

    auto doStartLive = [this, pName, sName]() {
        setStatus(QStringLiteral("正在请求 B 站开播与推流码..."));
        liveService_->startLive(pName, sName, [this](const StartLiveResult &res) {
            setBusy(false);
            if (res.isSuccess()) {
                lastStreamResult_ = res;
                refreshStreamUi();

                QString statusMsg = QStringLiteral("开播成功！已获取推流码");
                if (autoApplyObsCheck_->isChecked()) {
                    const auto proto = static_cast<StreamProtocol>(protocolCombo_->currentData().toInt());
                    StreamEndpoint ep = currentSelectedEndpoint();
                    StreamProtocol appliedProto = proto;
                    if (!ep.isValid() && res.rtmp1.isValid()) {
                        ep = res.rtmp1;
                        appliedProto = StreamProtocol::Rtmp1;
                    }
                    QString applyErr;
                    if (obsBridge_->applyStreamEndpoint(appliedProto, ep, &applyErr)) {
                        statusMsg += QStringLiteral("并写入 OBS 推流设置");
                        if (autoStartObsCheck_->isChecked()) {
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

void BiliLiveDock::onProtocolChanged(int)
{
    onSettingsChanged();
    refreshStreamUi();
}

void BiliLiveDock::onCopyServerClicked()
{
    const StreamEndpoint ep = currentSelectedEndpoint();
    if (!ep.addr.isEmpty()) {
        QApplication::clipboard()->setText(ep.addr);
        setStatus(QStringLiteral("已复制服务器地址"));
    }
}

void BiliLiveDock::onCopyKeyClicked()
{
    const StreamEndpoint ep = currentSelectedEndpoint();
    if (!ep.code.isEmpty()) {
        QApplication::clipboard()->setText(ep.code);
        setStatus(QStringLiteral("已复制推流码"));
    }
}

void BiliLiveDock::onToggleKeyVisibilityClicked()
{
    showStreamKey_ = !showStreamKey_;
    keyEdit_->setEchoMode(showStreamKey_ ? QLineEdit::Normal : QLineEdit::Password);
    toggleKeyBtn_->setText(showStreamKey_ ? QStringLiteral("隐藏") : QStringLiteral("显示"));
}

void BiliLiveDock::onApplyToObsClicked()
{
    const auto proto = static_cast<StreamProtocol>(protocolCombo_->currentData().toInt());
    QString err;
    if (obsBridge_->applyStreamEndpoint(proto, currentSelectedEndpoint(), &err)) {
        setStatus(QStringLiteral("已将当前推流协议写入 OBS 推流设置"));
    } else {
        setStatus(err, true);
    }
}

void BiliLiveDock::onSettingsChanged()
{
    AppSettings s;
    s.autoApplyObsService = autoApplyObsCheck_->isChecked();
    s.autoStartObsStreaming = autoStartObsCheck_->isChecked();
    s.obsStopBehavior = static_cast<ObsStopBehavior>(obsStopBehaviorCombo_->currentData().toInt());
    s.preferredProtocol = static_cast<StreamProtocol>(protocolCombo_->currentData().toInt());
    userService_->saveSettings(s);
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

    setStatus(QStringLiteral("正在同步关闭 B 站直播间..."));
    liveService_->stopLive([this](bool ok, const QString &msg) {
        if (ok) {
            lastStreamResult_ = StartLiveResult{};
            refreshStreamUi();
        }
        setStatus(msg, !ok);
    });
}

void BiliLiveDock::onObsExiting()
{
    if (liveService_->isLive()) {
        liveService_->stopLive(nullptr);
    }
    configStore_->save();
}

} // namespace olivetools
