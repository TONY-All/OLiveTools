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
    liveService_->fetchCoverInfo([this](bool ok, const CoverInfo &info, const QString &) {
        if (ok) {
            currentCover_ = info;
            renderHistoryGrid();
        }
    });

    liveService_->fetchCoverHistory([this](bool ok, const QVector<CoverHistoryItem> &items, const QString &err) {
        if (!ok) {
            setStatus(QStringLiteral("获取云端历史封面失败: %1").arg(err), true);
            return;
        }
        historyItems_ = items;
        renderHistoryGrid();
        if (items.isEmpty() && !currentCover_.isValid()) {
            setStatus(QStringLiteral("暂无云端历史封面记录，可从下方上传新封面"));
        } else if (currentCover_.isValid() && currentCover_.auditStatus == 0) {
            setStatus(QStringLiteral("当前有新封面正在审核中（已展示在首位），另有 %1 条云端历史封面").arg(items.size()));
        } else {
            setStatus(QStringLiteral("已加载 %1 条云端历史封面").arg(items.size()));
        }
    });
}

void CoverManagerDialog::renderHistoryGrid()
{
    while (QLayoutItem *child = historyGrid_->takeAt(0)) {
        if (child->widget()) child->widget()->deleteLater();
        delete child;
    }

    struct DisplayCard {
        QString url;
        QString label;
        QString borderColor;
        QString labelColor;
        bool clickable = false;
        QString tooltip;
    };

    QVector<DisplayCard> cards;

    // 若当前 PreLive 封面（如审核中/未通过）不在历史列表中，优先展示在首位
    if (currentCover_.isValid()) {
        const QString curNorm = normalizeHttpsUrl(currentCover_.url);
        bool existsInHistory = false;
        for (const auto &h : historyItems_) {
            if (normalizeHttpsUrl(h.coverUrl) == curNorm) {
                existsInHistory = true;
                break;
            }
        }
        if (!existsInHistory) {
            DisplayCard c;
            c.url = currentCover_.url;
            c.clickable = false;
            if (currentCover_.auditStatus == 0) {
                c.label = QStringLiteral("审核中");
                c.borderColor = QStringLiteral("#f6ad55");
                c.labelColor = QStringLiteral("#f6ad55");
                c.tooltip = QStringLiteral("新上传封面正在 B 站审核中");
            } else if (currentCover_.auditStatus == -1 || currentCover_.auditStatus == 2) {
                c.label = QStringLiteral("未通过");
                c.borderColor = QStringLiteral("#fc8181");
                c.labelColor = QStringLiteral("#fc8181");
                c.tooltip = currentCover_.auditReason.isEmpty() ? QStringLiteral("封面审核未通过") : currentCover_.auditReason;
            } else {
                c.label = QStringLiteral("当前封面");
                c.borderColor = QStringLiteral("#4c6ef5");
                c.labelColor = QStringLiteral("#6ea8fe");
            }
            cards.push_back(c);
        }
    }

    const int maxHist = qMin(static_cast<int>(historyItems_.size()), 5);
    for (int i = 0; i < maxHist; ++i) {
        const auto &item = historyItems_[i];
        DisplayCard c;
        c.url = item.coverUrl;
        if (item.inUse) {
            c.label = QStringLiteral("使用中 · 评分 %1").arg(item.score);
            c.borderColor = QStringLiteral("#4c6ef5");
            c.labelColor = QStringLiteral("#6ea8fe");
            c.clickable = false;
        } else {
            c.label = QStringLiteral("评分 %1").arg(item.score);
            c.borderColor = QStringLiteral("#4a4f5e");
            c.labelColor = QStringLiteral("#888888");
            c.clickable = !isLive_;
            c.tooltip = isLive_ ? QStringLiteral("直播中不可切换当前封面") : QStringLiteral("点击一键切换为此封面");
        }
        cards.push_back(c);
    }

    if (cards.isEmpty()) {
        auto *empty = new QLabel(QStringLiteral("暂无云端历史封面"), historyContainer_);
        empty->setAlignment(Qt::AlignCenter);
        empty->setStyleSheet("color: #888888; padding: 16px;");
        historyGrid_->addWidget(empty, 0, 0);
        return;
    }

    const qreal dpr = devicePixelRatioF();
    constexpr int kThumbW = 104;
    constexpr int kThumbH = 78; // 4:3

    const int total = qMin(static_cast<int>(cards.size()), 6);
    for (int i = 0; i < total; ++i) {
        const auto &c = cards[i];
        auto *card = new QWidget(historyContainer_);
        auto *cardLayout = new QVBoxLayout(card);
        cardLayout->setContentsMargins(2, 2, 2, 2);
        cardLayout->setSpacing(4);

        auto *thumbBtn = new QPushButton(card);
        thumbBtn->setFixedSize(kThumbW + 4, kThumbH + 4);
        thumbBtn->setIconSize(QSize(kThumbW, kThumbH));
        thumbBtn->setFlat(true);
        thumbBtn->setText(QStringLiteral("加载中"));
        if (!c.tooltip.isEmpty()) {
            thumbBtn->setToolTip(c.tooltip);
        }

        if (c.clickable) {
            thumbBtn->setCursor(Qt::PointingHandCursor);
            thumbBtn->setStyleSheet(
                QStringLiteral("QPushButton { border: 1px solid %1; border-radius: 4px; padding: 0; }"
                               "QPushButton:hover { border: 2px solid #4c6ef5; }")
                    .arg(c.borderColor));
            const QString targetUrl = c.url;
            connect(thumbBtn, &QPushButton::clicked, this, [this, targetUrl]() {
                onHistoryCoverClicked(targetUrl);
            });
        } else {
            thumbBtn->setStyleSheet(
                QStringLiteral("QPushButton { border: 2px solid %1; border-radius: 4px; padding: 0; }").arg(c.borderColor));
            thumbBtn->setEnabled(false);
        }

        auto *metaLbl = new QLabel(c.label, card);
        metaLbl->setAlignment(Qt::AlignCenter);
        metaLbl->setStyleSheet(
            QStringLiteral("color: %1; font-size: 11px; %2")
                .arg(c.labelColor, c.clickable ? QString() : QStringLiteral("font-weight: bold;")));

        cardLayout->addWidget(thumbBtn, 0, Qt::AlignCenter);
        cardLayout->addWidget(metaLbl);
        historyGrid_->addWidget(card, 0, i);

        // 异步加载 4:3 缩略图
        QPointer<QPushButton> btnPtr(thumbBtn);
        apiClient_->downloadBytes(normalizeHttpsUrl(c.url), [btnPtr, dpr](bool ok, const QByteArray &bytes, const QString &) {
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
