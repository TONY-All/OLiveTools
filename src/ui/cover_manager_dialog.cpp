#include "ui/cover_manager_dialog.hpp"

#include <QDialogButtonBox>
#include <QFileDialog>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QImage>
#include <QPixmap>
#include <QPointer>
#include <QVBoxLayout>

#include "core/bili_api_client.hpp"
#include "core/live_service.hpp"
#include "ui/avatar_helper.hpp"
#include "ui/cover_crop_widget.hpp"

namespace olivetools {

namespace {
QString normalizeHttpsUrl(QString url)
{
    if (url.startsWith("http://", Qt::CaseInsensitive)) {
        url.replace(0, 7, "https://");
    }
    return url;
}
} // namespace

CoverManagerDialog::CoverManagerDialog(LiveService *liveService, BiliApiClient *apiClient, bool isLive, QWidget *parent)
    : QDialog(parent), liveService_(liveService), apiClient_(apiClient), isLive_(isLive)
{
    setWindowTitle(QStringLiteral("直播间封面管理"));
    setModal(true);
    setMinimumWidth(620);
    resize(650, 560);

    buildUi();
    loadHistory();
}

void CoverManagerDialog::buildUi()
{
    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(14, 14, 14, 14);
    root->setSpacing(10);

    // 1. 云端历史封面区
    auto *historyGroup = new QGroupBox(QStringLiteral("云端历史封面（近 5 条）"), this);
    auto *historyLayout = new QVBoxLayout(historyGroup);
    historyLayout->setSpacing(8);

    historyHintLabel_ = new QLabel(
        isLive_
            ? QStringLiteral("直播中不可切换当前封面，仅支持下方上传新封面并提交审核")
            : QStringLiteral("单击下方任意历史封面即可一键切换为主封面（无需重新上传）"),
        historyGroup);
    historyHintLabel_->setWordWrap(true);
    historyHintLabel_->setStyleSheet("color: #888888; font-size: 12px;");
    historyLayout->addWidget(historyHintLabel_);

    historyContainer_ = new QWidget(historyGroup);
    historyGrid_ = new QGridLayout(historyContainer_);
    historyGrid_->setContentsMargins(0, 0, 0, 0);
    historyGrid_->setSpacing(8);
    historyLayout->addWidget(historyContainer_);
    root->addWidget(historyGroup);

    // 2. 本地选图 & 4:3 交互裁剪区
    auto *uploadGroup = new QGroupBox(QStringLiteral("上传新封面（4:3 交互裁剪）"), this);
    auto *uploadRow = new QHBoxLayout(uploadGroup);
    uploadRow->setSpacing(14);

    auto *leftCol = new QVBoxLayout();
    leftCol->setSpacing(8);
    cropWidget_ = new CoverCropWidget(uploadGroup);
    leftCol->addWidget(cropWidget_, 0, Qt::AlignCenter);

    auto *zoomRow = new QHBoxLayout();
    zoomRow->addWidget(new QLabel(QStringLiteral("缩放:"), uploadGroup));
    zoomSlider_ = new QSlider(Qt::Horizontal, uploadGroup);
    zoomSlider_->setRange(100, 400);
    zoomSlider_->setValue(100);
    zoomSlider_->setEnabled(false);
    zoomValueLabel_ = new QLabel(QStringLiteral("100%"), uploadGroup);
    zoomValueLabel_->setFixedWidth(40);
    zoomRow->addWidget(zoomSlider_, 1);
    zoomRow->addWidget(zoomValueLabel_);
    leftCol->addLayout(zoomRow);

    connect(zoomSlider_, &QSlider::valueChanged, this, [this](int val) {
        zoomValueLabel_->setText(QStringLiteral("%1%").arg(val));
        cropWidget_->setZoomPercent(val);
    });
    connect(cropWidget_, &CoverCropWidget::zoomPercentChanged, this, [this](int val) {
        zoomSlider_->blockSignals(true);
        zoomSlider_->setValue(val);
        zoomSlider_->blockSignals(false);
        zoomValueLabel_->setText(QStringLiteral("%1%").arg(val));
    });

    auto *rightCol = new QVBoxLayout();
    rightCol->setSpacing(10);

    auto *tipsLabel = new QLabel(
        QStringLiteral("• 拖动左侧图片调整裁剪位置\n"
                       "• 使用滑块或鼠标滚轮缩放\n"
                       "• 输出官方标准 4:3（720×540）JPEG\n"
                       "• 虚线内框为核心内容安全区\n"
                       "• APP 端默认仅展示 4:3 封面"),
        uploadGroup);
    tipsLabel->setWordWrap(true);
    tipsLabel->setStyleSheet("color: #888888; font-size: 12px; line-height: 1.4;");

    chooseImageBtn_ = new QPushButton(QStringLiteral("选择本地图片..."), uploadGroup);
    chooseImageBtn_->setMinimumHeight(34);
    connect(chooseImageBtn_, &QPushButton::clicked, this, &CoverManagerDialog::onChooseLocalImageClicked);

    uploadSubmitBtn_ = new QPushButton(
        isLive_ ? QStringLiteral("上传并提交审核") : QStringLiteral("上传并设为封面"),
        uploadGroup);
    uploadSubmitBtn_->setMinimumHeight(36);
    uploadSubmitBtn_->setEnabled(false);
    connect(uploadSubmitBtn_, &QPushButton::clicked, this, &CoverManagerDialog::onUploadSubmitClicked);

    rightCol->addWidget(tipsLabel);
    rightCol->addStretch(1);
    rightCol->addWidget(chooseImageBtn_);
    rightCol->addWidget(uploadSubmitBtn_);

    uploadRow->addLayout(leftCol);
    uploadRow->addLayout(rightCol, 1);
    root->addWidget(uploadGroup);

    // 底部状态紧贴卡片下方
    statusLabel_ = new QLabel(QStringLiteral("正在加载历史封面..."), this);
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

void CoverManagerDialog::loadHistory()
{
    liveService_->fetchCoverHistory([this](bool ok, const QVector<CoverHistoryItem> &items, const QString &err) {
        if (!ok) {
            setStatus(QStringLiteral("获取云端历史封面失败: %1").arg(err), true);
            return;
        }
        renderHistoryGrid(items);
        if (items.isEmpty()) {
            setStatus(QStringLiteral("暂无云端历史封面记录，可从下方上传新封面"));
        } else {
            setStatus(QStringLiteral("已加载 %1 条云端历史封面").arg(items.size()));
        }
    });
}

void CoverManagerDialog::renderHistoryGrid(const QVector<CoverHistoryItem> &items)
{
    while (QLayoutItem *child = historyGrid_->takeAt(0)) {
        if (child->widget()) child->widget()->deleteLater();
        delete child;
    }

    if (items.isEmpty()) {
        auto *empty = new QLabel(QStringLiteral("暂无云端历史封面"), historyContainer_);
        empty->setAlignment(Qt::AlignCenter);
        empty->setStyleSheet("color: #888888; padding: 16px;");
        historyGrid_->addWidget(empty, 0, 0);
        return;
    }

    const qreal dpr = devicePixelRatioF();
    constexpr int kThumbW = 104;
    constexpr int kThumbH = 78; // 4:3

    const int count = qMin(static_cast<int>(items.size()), 5);
    for (int i = 0; i < count; ++i) {
        const auto &item = items[i];
        auto *card = new QWidget(historyContainer_);
        auto *cardLayout = new QVBoxLayout(card);
        cardLayout->setContentsMargins(2, 2, 2, 2);
        cardLayout->setSpacing(4);

        auto *thumbBtn = new QPushButton(card);
        thumbBtn->setFixedSize(kThumbW + 4, kThumbH + 4);
        thumbBtn->setIconSize(QSize(kThumbW, kThumbH));
        thumbBtn->setFlat(true);
        thumbBtn->setText(QStringLiteral("加载中"));

        if (item.inUse) {
            thumbBtn->setStyleSheet("QPushButton { border: 2px solid #4c6ef5; border-radius: 4px; padding: 0; }");
            thumbBtn->setEnabled(false);
        } else if (isLive_) {
            thumbBtn->setStyleSheet("QPushButton { border: 1px solid #4a4f5e; border-radius: 4px; padding: 0; }");
            thumbBtn->setEnabled(false);
            thumbBtn->setToolTip(QStringLiteral("直播中不可切换当前封面"));
        } else {
            thumbBtn->setCursor(Qt::PointingHandCursor);
            thumbBtn->setStyleSheet(
                "QPushButton { border: 1px solid #4a4f5e; border-radius: 4px; padding: 0; }"
                "QPushButton:hover { border: 2px solid #4c6ef5; }");
            thumbBtn->setToolTip(QStringLiteral("点击一键切换为此封面"));
            const QString targetUrl = item.coverUrl;
            connect(thumbBtn, &QPushButton::clicked, this, [this, targetUrl]() {
                onHistoryCoverClicked(targetUrl);
            });
        }

        const QString metaText = item.inUse
                                     ? QStringLiteral("使用中 · 评分 %1").arg(item.score)
                                     : QStringLiteral("评分 %1").arg(item.score);
        auto *metaLbl = new QLabel(metaText, card);
        metaLbl->setAlignment(Qt::AlignCenter);
        metaLbl->setStyleSheet(item.inUse ? "color: #6ea8fe; font-size: 11px; font-weight: bold;" : "color: #888888; font-size: 11px;");

        cardLayout->addWidget(thumbBtn, 0, Qt::AlignCenter);
        cardLayout->addWidget(metaLbl);
        historyGrid_->addWidget(card, 0, i);

        // 异步加载 4:3 缩略图
        QPointer<QPushButton> btnPtr(thumbBtn);
        apiClient_->downloadBytes(normalizeHttpsUrl(item.coverUrl), [btnPtr, dpr](bool ok, const QByteArray &bytes, const QString &) {
            if (!btnPtr || !ok) return;
            QPixmap pm;
            if (!pm.loadFromData(bytes)) return;
            btnPtr->setText(QString());
            btnPtr->setIcon(QIcon(ui::makeRoundedCover(pm, kThumbW, kThumbH, 4, dpr)));
        });
    }
}

void CoverManagerDialog::onHistoryCoverClicked(const QString &coverUrl)
{
    if (isLive_ || busy_) return;
    setBusy(true);
    setStatus(QStringLiteral("正在切换历史封面..."));
    liveService_->switchCoverUrl(coverUrl, [this](bool ok, const QString &msg) {
        setBusy(false);
        setStatus(msg, !ok);
        if (ok) {
            emit coverUpdated();
            loadHistory();
        }
    });
}

void CoverManagerDialog::onChooseLocalImageClicked()
{
    const QString path = QFileDialog::getOpenFileName(
        this,
        QStringLiteral("选择直播封面图片"),
        QString(),
        QStringLiteral("图片文件 (*.png *.jpg *.jpeg *.webp *.bmp);;所有文件 (*.*)"));
    if (path.isEmpty()) return;

    QImage img(path);
    if (img.isNull()) {
        setStatus(QStringLiteral("无法读取所选图片文件"), true);
        return;
    }

    if (cropWidget_->setImage(img)) {
        zoomSlider_->setEnabled(true);
        zoomSlider_->setValue(100);
        uploadSubmitBtn_->setEnabled(true);
        setStatus(QStringLiteral("已加载图片（%1×%2），拖动/缩放调整 4:3 裁剪区域后点击上传")
                      .arg(img.width())
                      .arg(img.height()));
    }
}

void CoverManagerDialog::onUploadSubmitClicked()
{
    if (!cropWidget_->hasImage() || busy_) return;

    const QByteArray jpegBytes = cropWidget_->renderCroppedJpeg(720, 540, 90);
    if (jpegBytes.isEmpty()) {
        setStatus(QStringLiteral("生成裁剪图片失败"), true);
        return;
    }

    setBusy(true);
    setStatus(QStringLiteral("正在上传封面（%1 KB）并提交审核...").arg(jpegBytes.size() / 1024));
    liveService_->uploadAndSubmitCover(jpegBytes, [this](bool ok, const QString &msg) {
        setBusy(false);
        setStatus(msg, !ok);
        if (ok) {
            emit coverUpdated();
            loadHistory();
        }
    });
}

void CoverManagerDialog::setBusy(bool busy)
{
    busy_ = busy;
    chooseImageBtn_->setEnabled(!busy);
    uploadSubmitBtn_->setEnabled(!busy && cropWidget_->hasImage());
    historyContainer_->setEnabled(!busy);
}

void CoverManagerDialog::setStatus(const QString &text, bool isError)
{
    statusLabel_->setText(text);
    statusLabel_->setStyleSheet(isError ? "color: #ff6b6b; font-size: 12px;" : "color: #888888; font-size: 12px;");
}

} // namespace olivetools
