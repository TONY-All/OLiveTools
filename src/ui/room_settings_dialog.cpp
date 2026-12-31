#include "ui/room_settings_dialog.hpp"

#include <QApplication>
#include <QClipboard>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QVBoxLayout>

#include "core/live_service.hpp"
#include "core/obs_stream_bridge.hpp"
#include "core/user_service.hpp"

namespace olivetools {

RoomSettingsDialog::RoomSettingsDialog(
    UserService *userService,
    LiveService *liveService,
    ObsStreamBridge *obsBridge,
    const StartLiveResult &streamResult,
    QWidget *parent)
    : QDialog(parent),
      userService_(userService),
      liveService_(liveService),
      obsBridge_(obsBridge),
      streamResult_(streamResult)
{
    setWindowTitle(QStringLiteral("B站直播与联动设置"));
    setModal(true);
    setMinimumWidth(480);
    resize(520, streamResult_.isSuccess() ? 600 : 440);

    buildUi();
    loadState();
}

void RoomSettingsDialog::buildUi()
{
    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(14, 14, 14, 14);
    root->setSpacing(10);

    // 1. 直播间配置
    auto *roomGroup = new QGroupBox(QStringLiteral("直播间配置"), this);
    auto *roomForm = new QFormLayout(roomGroup);
    roomForm->setFieldGrowthPolicy(QFormLayout::ExpandingFieldsGrow);
    roomForm->setSpacing(8);

    auto *titleRow = new QHBoxLayout();
    titleEdit_ = new QLineEdit(roomGroup);
    titleEdit_->setPlaceholderText(QStringLiteral("输入直播标题..."));
    updateTitleBtn_ = new QPushButton(QStringLiteral("更新"), roomGroup);
    updateTitleBtn_->setSizePolicy(QSizePolicy::Minimum, QSizePolicy::Fixed);
    connect(updateTitleBtn_, &QPushButton::clicked, this, &RoomSettingsDialog::onUpdateTitleClicked);
    titleRow->addWidget(titleEdit_, 1);
    titleRow->addWidget(updateTitleBtn_);
    roomForm->addRow(QStringLiteral("直播标题:"), titleRow);

    auto *annRow = new QHBoxLayout();
    announcementEdit_ = new QLineEdit(roomGroup);
    announcementEdit_->setMaxLength(60);
    announcementEdit_->setPlaceholderText(QStringLiteral("输入主播公告（最多60字，留空隐藏）"));
    updateAnnouncementBtn_ = new QPushButton(QStringLiteral("更新"), roomGroup);
    updateAnnouncementBtn_->setSizePolicy(QSizePolicy::Minimum, QSizePolicy::Fixed);
    connect(updateAnnouncementBtn_, &QPushButton::clicked, this, &RoomSettingsDialog::onUpdateAnnouncementClicked);
    annRow->addWidget(announcementEdit_, 1);
    annRow->addWidget(updateAnnouncementBtn_);
    roomForm->addRow(QStringLiteral("主播公告:"), annRow);

    auto *areaContainer = new QVBoxLayout();
    areaContainer->setSpacing(6);

    areaSearchEdit_ = new QLineEdit(roomGroup);
    areaSearchEdit_->setClearButtonEnabled(true);
    areaSearchEdit_->setPlaceholderText(QStringLiteral("搜索分区（支持中文或拼音，如：植物 / lol）..."));
    connect(areaSearchEdit_, &QLineEdit::textChanged, this, &RoomSettingsDialog::onAreaSearchChanged);
    areaContainer->addWidget(areaSearchEdit_);

    auto *areaRow = new QHBoxLayout();
    parentAreaCombo_ = new QComboBox(roomGroup);
    parentAreaCombo_->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    parentAreaCombo_->setMinimumContentsLength(6);
    subAreaCombo_ = new QComboBox(roomGroup);
    subAreaCombo_->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    subAreaCombo_->setMinimumContentsLength(6);
    updateAreaBtn_ = new QPushButton(QStringLiteral("更新"), roomGroup);
    updateAreaBtn_->setSizePolicy(QSizePolicy::Minimum, QSizePolicy::Fixed);
    connect(parentAreaCombo_, QOverload<int>::of(&QComboBox::currentIndexChanged), this, &RoomSettingsDialog::onParentAreaChanged);
    connect(updateAreaBtn_, &QPushButton::clicked, this, &RoomSettingsDialog::onUpdateAreaClicked);
    areaRow->addWidget(parentAreaCombo_, 1);
    areaRow->addWidget(subAreaCombo_, 1);
    areaRow->addWidget(updateAreaBtn_);
    areaContainer->addLayout(areaRow);
    roomForm->addRow(QStringLiteral("直播分区:"), areaContainer);

    syncProfileBtn_ = new QPushButton(QStringLiteral("从 B 站同步房间标题、公告与分区"), roomGroup);
    connect(syncProfileBtn_, &QPushButton::clicked, this, &RoomSettingsDialog::onSyncRoomProfileClicked);
    roomForm->addRow(QString(), syncProfileBtn_);

    root->addWidget(roomGroup);

    // 2. OBS 联动设置
    auto *linkGroup = new QGroupBox(QStringLiteral("OBS 联动与推流协议"), this);
    auto *linkLayout = new QVBoxLayout(linkGroup);
    linkLayout->setSpacing(8);

    autoApplyObsCheck_ = new QCheckBox(QStringLiteral("开播时自动写入 OBS 推流设置"), linkGroup);
    autoStartObsCheck_ = new QCheckBox(QStringLiteral("开播后自动开始 OBS 推流"), linkGroup);
    linkLayout->addWidget(autoApplyObsCheck_);
    linkLayout->addWidget(autoStartObsCheck_);

    auto *linkForm = new QFormLayout();
    linkForm->setFieldGrowthPolicy(QFormLayout::ExpandingFieldsGrow);

    obsStopBehaviorCombo_ = new QComboBox(linkGroup);
    obsStopBehaviorCombo_->addItem(QStringLiteral("弹窗二次确认后关闭 B 站直播间"), static_cast<int>(ObsStopBehavior::Confirm));
    obsStopBehaviorCombo_->addItem(QStringLiteral("直接自动关闭 B 站直播间"), static_cast<int>(ObsStopBehavior::AutoStop));
    obsStopBehaviorCombo_->addItem(QStringLiteral("不联动（仅手动点击停播）"), static_cast<int>(ObsStopBehavior::Manual));
    linkForm->addRow(QStringLiteral("OBS 停止推流时:"), obsStopBehaviorCombo_);

    stopDelaySpin_ = new QSpinBox(linkGroup);
    stopDelaySpin_->setRange(0, 60);
    stopDelaySpin_->setSuffix(QStringLiteral(" 秒"));
    stopDelaySpin_->setToolTip(QStringLiteral("停止 OBS 推流后延迟指定秒数再关闭 B 站直播间，避免直播画面延迟导致末尾内容被截断"));
    linkForm->addRow(QStringLiteral("停播延迟缓冲:"), stopDelaySpin_);

    protocolCombo_ = new QComboBox(linkGroup);
    protocolCombo_->addItem(QStringLiteral("RTMP-1 (默认)"), static_cast<int>(StreamProtocol::Rtmp1));
    protocolCombo_->addItem(QStringLiteral("RTMP-2 (备用)"), static_cast<int>(StreamProtocol::Rtmp2));
    protocolCombo_->addItem(QStringLiteral("SRT (仅标准 srt:// 可用)"), static_cast<int>(StreamProtocol::Srt));
    linkForm->addRow(QStringLiteral("首选推流协议:"), protocolCombo_);

    linkLayout->addLayout(linkForm);
    root->addWidget(linkGroup);

    connect(autoApplyObsCheck_, &QCheckBox::toggled, this, &RoomSettingsDialog::onSettingsChanged);
    connect(autoStartObsCheck_, &QCheckBox::toggled, this, &RoomSettingsDialog::onSettingsChanged);
    connect(obsStopBehaviorCombo_, QOverload<int>::of(&QComboBox::currentIndexChanged), this, &RoomSettingsDialog::onSettingsChanged);
    connect(stopDelaySpin_, QOverload<int>::of(&QSpinBox::valueChanged), this, &RoomSettingsDialog::onSettingsChanged);
    connect(protocolCombo_, QOverload<int>::of(&QComboBox::currentIndexChanged), this, &RoomSettingsDialog::onProtocolChanged);

    // 3. 推流码详情（已开播时显示）
    streamGroup_ = new QGroupBox(QStringLiteral("当前推流码信息"), this);
    auto *streamForm = new QFormLayout(streamGroup_);
    streamForm->setFieldGrowthPolicy(QFormLayout::ExpandingFieldsGrow);
    streamForm->setSpacing(8);

    auto *serverRow = new QHBoxLayout();
    serverEdit_ = new QLineEdit(streamGroup_);
    serverEdit_->setReadOnly(true);
    copyServerBtn_ = new QPushButton(QStringLiteral("复制"), streamGroup_);
    copyServerBtn_->setSizePolicy(QSizePolicy::Minimum, QSizePolicy::Fixed);
    connect(copyServerBtn_, &QPushButton::clicked, this, &RoomSettingsDialog::onCopyServerClicked);
    serverRow->addWidget(serverEdit_, 1);
    serverRow->addWidget(copyServerBtn_);
    streamForm->addRow(QStringLiteral("服务器地址:"), serverRow);

    auto *keyRow = new QHBoxLayout();
    keyEdit_ = new QLineEdit(streamGroup_);
    keyEdit_->setReadOnly(true);
    keyEdit_->setEchoMode(QLineEdit::Password);
    toggleKeyBtn_ = new QPushButton(QStringLiteral("显示"), streamGroup_);
    toggleKeyBtn_->setSizePolicy(QSizePolicy::Minimum, QSizePolicy::Fixed);
    copyKeyBtn_ = new QPushButton(QStringLiteral("复制"), streamGroup_);
    copyKeyBtn_->setSizePolicy(QSizePolicy::Minimum, QSizePolicy::Fixed);
    connect(toggleKeyBtn_, &QPushButton::clicked, this, &RoomSettingsDialog::onToggleKeyVisibilityClicked);
    connect(copyKeyBtn_, &QPushButton::clicked, this, &RoomSettingsDialog::onCopyKeyClicked);
    keyRow->addWidget(keyEdit_, 1);
    keyRow->addWidget(toggleKeyBtn_);
    keyRow->addWidget(copyKeyBtn_);
    streamForm->addRow(QStringLiteral("推流码:"), keyRow);

    applyObsBtn_ = new QPushButton(QStringLiteral("将当前协议写入 OBS 推流设置"), streamGroup_);
    connect(applyObsBtn_, &QPushButton::clicked, this, &RoomSettingsDialog::onApplyToObsClicked);
    streamForm->addRow(QString(), applyObsBtn_);

    root->addWidget(streamGroup_);

    // 底部状态与关闭按钮
    statusLabel_ = new QLabel(QStringLiteral("修改设置将自动保存"), this);
    statusLabel_->setWordWrap(true);
    statusLabel_->setStyleSheet("color: #888888; font-size: 12px;");
    root->addWidget(statusLabel_);

    auto *buttonBox = new QDialogButtonBox(QDialogButtonBox::Close, this);
    buttonBox->button(QDialogButtonBox::Close)->setText(QStringLiteral("关闭"));
    connect(buttonBox, &QDialogButtonBox::rejected, this, &QDialog::accept);
    root->addWidget(buttonBox);
}

void RoomSettingsDialog::loadState()
{
    const AccountInfo acc = userService_->currentAccount();
    titleEdit_->setText(acc.lastTitle);
    announcementEdit_->setText(acc.lastAnnouncement);

    if (liveService_->cachedPartitions().isEmpty()) {
        liveService_->fetchPartitions([this, acc](bool ok, const QVector<AreaCategory> &, const QString &err) {
            if (!ok) {
                setStatus(QStringLiteral("分区加载失败: %1").arg(err), true);
                return;
            }
            populatePartitions(acc.lastParentAreaName, acc.lastSubAreaName);
        });
    } else {
        populatePartitions(acc.lastParentAreaName, acc.lastSubAreaName);
    }

    const AppSettings s = userService_->settings();
    autoApplyObsCheck_->blockSignals(true);
    autoStartObsCheck_->blockSignals(true);
    obsStopBehaviorCombo_->blockSignals(true);
    stopDelaySpin_->blockSignals(true);
    protocolCombo_->blockSignals(true);

    autoApplyObsCheck_->setChecked(s.autoApplyObsService);
    autoStartObsCheck_->setChecked(s.autoStartObsStreaming);
    obsStopBehaviorCombo_->setCurrentIndex(obsStopBehaviorCombo_->findData(static_cast<int>(s.obsStopBehavior)));
    stopDelaySpin_->setValue(s.stopLiveDelaySeconds);
    protocolCombo_->setCurrentIndex(protocolCombo_->findData(static_cast<int>(s.preferredProtocol)));

    autoApplyObsCheck_->blockSignals(false);
    autoStartObsCheck_->blockSignals(false);
    obsStopBehaviorCombo_->blockSignals(false);
    stopDelaySpin_->blockSignals(false);
    protocolCombo_->blockSignals(false);

    refreshStreamUi();
}

void RoomSettingsDialog::populatePartitions(const QString &selectParent, const QString &selectSub)
{
    const auto &allCats = liveService_->cachedPartitions();
    if (allCats.isEmpty()) return;

    const QString keyword = areaSearchEdit_ ? areaSearchEdit_->text().trimmed() : QString();
    filteredPartitions_.clear();

    if (keyword.isEmpty()) {
        filteredPartitions_ = allCats;
    } else {
        for (const auto &cat : allCats) {
            const bool parentMatch = cat.name.contains(keyword, Qt::CaseInsensitive);
            if (parentMatch) {
                filteredPartitions_.push_back(cat);
                continue;
            }
            AreaCategory matchedCat;
            matchedCat.name = cat.name;
            for (const auto &sub : cat.subAreas) {
                if (sub.name.contains(keyword, Qt::CaseInsensitive) ||
                    sub.pinyin.contains(keyword, Qt::CaseInsensitive)) {
                    matchedCat.subAreas.push_back(sub);
                }
            }
            if (!matchedCat.subAreas.isEmpty()) {
                filteredPartitions_.push_back(matchedCat);
            }
        }
    }

    parentAreaCombo_->blockSignals(true);
    parentAreaCombo_->clear();
    for (const auto &cat : filteredPartitions_) {
        parentAreaCombo_->addItem(cat.name);
    }

    if (filteredPartitions_.isEmpty()) {
        parentAreaCombo_->blockSignals(false);
        subAreaCombo_->clear();
        subAreaCombo_->addItem(QStringLiteral("无匹配分区"));
        subAreaCombo_->setEnabled(false);
        updateAreaBtn_->setEnabled(false);
        return;
    }

    subAreaCombo_->setEnabled(true);
    updateAreaBtn_->setEnabled(true);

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

void RoomSettingsDialog::onAreaSearchChanged(const QString &)
{
    const QString curParent = parentAreaCombo_->currentText();
    const QString curSub = subAreaCombo_->isEnabled() ? subAreaCombo_->currentText() : QString();
    populatePartitions(curParent, curSub);
}

void RoomSettingsDialog::onParentAreaChanged(int index)
{
    subAreaCombo_->clear();
    if (index < 0 || index >= filteredPartitions_.size()) return;
    for (const auto &sub : filteredPartitions_[index].subAreas) {
        subAreaCombo_->addItem(sub.name, sub.id);
    }
}

void RoomSettingsDialog::refreshStreamUi()
{
    const bool hasStream = streamResult_.isSuccess();
    streamGroup_->setVisible(hasStream);
    if (!hasStream) return;

    const StreamEndpoint ep = currentSelectedEndpoint();
    serverEdit_->setText(ep.addr.isEmpty() ? QStringLiteral("当前协议无可用地址") : ep.addr);
    keyEdit_->setText(ep.code);
    copyServerBtn_->setEnabled(!ep.addr.isEmpty());
    copyKeyBtn_->setEnabled(!ep.code.isEmpty());
    applyObsBtn_->setEnabled(ep.isValid());
}

void RoomSettingsDialog::setStatus(const QString &text, bool isError)
{
    statusLabel_->setText(text);
    statusLabel_->setStyleSheet(isError ? "color: #ff6b6b; font-size: 12px;" : "color: #888888; font-size: 12px;");
}

StreamEndpoint RoomSettingsDialog::currentSelectedEndpoint() const
{
    const auto proto = static_cast<StreamProtocol>(protocolCombo_->currentData().toInt());
    switch (proto) {
    case StreamProtocol::Rtmp2:
        return streamResult_.rtmp2;
    case StreamProtocol::Srt:
        return streamResult_.srt;
    case StreamProtocol::Rtmp1:
    default:
        return streamResult_.rtmp1;
    }
}

void RoomSettingsDialog::onSyncRoomProfileClicked()
{
    setStatus(QStringLiteral("正在从 B 站同步房间信息..."));
    liveService_->syncRoomProfile([this](bool ok, const RoomProfile &profile, const QString &err) {
        if (!ok) {
            setStatus(err, true);
            return;
        }
        titleEdit_->setText(profile.title);
        announcementEdit_->setText(profile.announcement);
        if (!profile.parentAreaName.isEmpty()) {
            populatePartitions(profile.parentAreaName, profile.subAreaName);
        }
        setStatus(QStringLiteral("已同步 B 站房间信息"));
        emit profileOrSettingsUpdated();
    });
}

void RoomSettingsDialog::onUpdateTitleClicked()
{
    const QString title = titleEdit_->text().trimmed();
    if (title.isEmpty()) {
        setStatus(QStringLiteral("直播标题不能为空"), true);
        return;
    }
    setStatus(QStringLiteral("正在更新直播标题..."));
    liveService_->updateTitle(title, [this](bool ok, const QString &msg) {
        setStatus(msg, !ok);
        if (ok) emit profileOrSettingsUpdated();
    });
}

void RoomSettingsDialog::onUpdateAnnouncementClicked()
{
    setStatus(QStringLiteral("正在更新主播公告..."));
    liveService_->updateAnnouncement(announcementEdit_->text().trimmed(), [this](bool ok, const QString &msg) {
        setStatus(msg, !ok);
        if (ok) emit profileOrSettingsUpdated();
    });
}

void RoomSettingsDialog::onUpdateAreaClicked()
{
    const QString pName = parentAreaCombo_->currentText();
    const QString sName = subAreaCombo_->currentText();
    if (pName.isEmpty() || sName.isEmpty()) {
        setStatus(QStringLiteral("请先选择完整的主/子分区"), true);
        return;
    }
    setStatus(QStringLiteral("正在更新直播分区..."));
    liveService_->updateArea(pName, sName, [this](bool ok, const QString &msg) {
        setStatus(msg, !ok);
        if (ok) emit profileOrSettingsUpdated();
    });
}

void RoomSettingsDialog::onSettingsChanged()
{
    AppSettings s;
    s.autoApplyObsService = autoApplyObsCheck_->isChecked();
    s.autoStartObsStreaming = autoStartObsCheck_->isChecked();
    s.obsStopBehavior = static_cast<ObsStopBehavior>(obsStopBehaviorCombo_->currentData().toInt());
    s.stopLiveDelaySeconds = stopDelaySpin_->value();
    s.preferredProtocol = static_cast<StreamProtocol>(protocolCombo_->currentData().toInt());
    userService_->saveSettings(s);
    setStatus(QStringLiteral("联动设置已保存"));
    emit profileOrSettingsUpdated();
}

void RoomSettingsDialog::onProtocolChanged(int)
{
    onSettingsChanged();
    refreshStreamUi();
}

void RoomSettingsDialog::onCopyServerClicked()
{
    const StreamEndpoint ep = currentSelectedEndpoint();
    if (!ep.addr.isEmpty()) {
        QApplication::clipboard()->setText(ep.addr);
        setStatus(QStringLiteral("已复制服务器地址"));
    }
}

void RoomSettingsDialog::onCopyKeyClicked()
{
    const StreamEndpoint ep = currentSelectedEndpoint();
    if (!ep.code.isEmpty()) {
        QApplication::clipboard()->setText(ep.code);
        setStatus(QStringLiteral("已复制推流码"));
    }
}

void RoomSettingsDialog::onToggleKeyVisibilityClicked()
{
    showStreamKey_ = !showStreamKey_;
    keyEdit_->setEchoMode(showStreamKey_ ? QLineEdit::Normal : QLineEdit::Password);
    toggleKeyBtn_->setText(showStreamKey_ ? QStringLiteral("隐藏") : QStringLiteral("显示"));
}

void RoomSettingsDialog::onApplyToObsClicked()
{
    const auto proto = static_cast<StreamProtocol>(protocolCombo_->currentData().toInt());
    QString err;
    if (obsBridge_->applyStreamEndpoint(proto, currentSelectedEndpoint(), &err)) {
        setStatus(QStringLiteral("已将当前推流协议写入 OBS 推流设置"));
    } else {
        setStatus(err, true);
    }
}

} // namespace olivetools
