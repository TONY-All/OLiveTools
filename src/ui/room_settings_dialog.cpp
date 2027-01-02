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
    setWindowTitle(QStringLiteral("OBS 联动与推流设置"));
    setModal(true);
    setMinimumWidth(460);
    resize(480, streamResult_.isSuccess() ? 420 : 280);

    buildUi();
    loadState();
}

void RoomSettingsDialog::buildUi()
{
    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(14, 14, 14, 14);
    root->setSpacing(10);

    // 1. OBS 联动设置
    auto *linkGroup = new QGroupBox(QStringLiteral("OBS 联动与推流线路"), this);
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
    linkForm->addRow(QStringLiteral("首选推流线路:"), protocolCombo_);

    linkLayout->addLayout(linkForm);
    root->addWidget(linkGroup);

    connect(autoApplyObsCheck_, &QCheckBox::toggled, this, &RoomSettingsDialog::onSettingsChanged);
    connect(autoStartObsCheck_, &QCheckBox::toggled, this, &RoomSettingsDialog::onSettingsChanged);
    connect(obsStopBehaviorCombo_, QOverload<int>::of(&QComboBox::currentIndexChanged), this, &RoomSettingsDialog::onSettingsChanged);
    connect(stopDelaySpin_, QOverload<int>::of(&QSpinBox::valueChanged), this, &RoomSettingsDialog::onSettingsChanged);
    connect(protocolCombo_, QOverload<int>::of(&QComboBox::currentIndexChanged), this, &RoomSettingsDialog::onProtocolChanged);

    // 2. 推流码详情（已开播时显示）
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

    applyObsBtn_ = new QPushButton(QStringLiteral("将当前线路写入 OBS 推流设置"), streamGroup_);
    connect(applyObsBtn_, &QPushButton::clicked, this, &RoomSettingsDialog::onApplyToObsClicked);
    streamForm->addRow(QString(), applyObsBtn_);

    root->addWidget(streamGroup_);

    // 底部状态紧贴最下方卡片，弹性留白放在状态栏与关闭按钮之间
    statusLabel_ = new QLabel(QStringLiteral("修改设置将自动保存"), this);
    statusLabel_->setWordWrap(true);
    statusLabel_->setAlignment(Qt::AlignLeft | Qt::AlignTop);
    statusLabel_->setStyleSheet("color: #888888; font-size: 12px;");
    root->addWidget(statusLabel_);
    root->addStretch(1);

    auto *buttonBox = new QDialogButtonBox(QDialogButtonBox::Close, this);
    buttonBox->button(QDialogButtonBox::Close)->setText(QStringLiteral("关闭"));
    connect(buttonBox, &QDialogButtonBox::rejected, this, &QDialog::accept);
    root->addWidget(buttonBox);
}

void RoomSettingsDialog::loadState()
{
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
    int protoIdx = protocolCombo_->findData(static_cast<int>(s.preferredProtocol));
    if (protoIdx < 0) protoIdx = 0;
    protocolCombo_->setCurrentIndex(protoIdx);

    autoApplyObsCheck_->blockSignals(false);
    autoStartObsCheck_->blockSignals(false);
    obsStopBehaviorCombo_->blockSignals(false);
    stopDelaySpin_->blockSignals(false);
    protocolCombo_->blockSignals(false);

    refreshStreamUi();
}

void RoomSettingsDialog::refreshStreamUi()
{
    const bool hasStream = streamResult_.isSuccess();
    streamGroup_->setVisible(hasStream);
    if (!hasStream) return;

    const StreamEndpoint ep = currentSelectedEndpoint();
    serverEdit_->setText(ep.addr.isEmpty() ? QStringLiteral("当前线路无可用地址") : ep.addr);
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
    case StreamProtocol::Rtmp1:
    default:
        return streamResult_.rtmp1;
    }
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
        setStatus(QStringLiteral("已将当前推流线路写入 OBS 推流设置"));
    } else {
        setStatus(err, true);
    }
}

} // namespace olivetools
