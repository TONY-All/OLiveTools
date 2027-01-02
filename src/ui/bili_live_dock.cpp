#include "ui/bili_live_dock.hpp"

#include <QHBoxLayout>
#include <QKeyEvent>
#include <QMessageBox>
#include <QScrollArea>
#include <QScrollBar>
#include <QVBoxLayout>

#include <algorithm>

#include "core/auth_service.hpp"
#include "core/bili_api_client.hpp"
#include "core/bili_protocol.hpp"
#include "core/config_store.hpp"
#include "core/live_service.hpp"
#include "core/obs_stream_bridge.hpp"
#include "core/user_service.hpp"
#include "ui/account_dialog.hpp"
#include "ui/avatar_helper.hpp"
#include "ui/cover_manager_dialog.hpp"
#include "ui/face_verify_dialog.hpp"
#include "ui/qr_login_dialog.hpp"
#include "ui/room_settings_dialog.hpp"

namespace olivetools {

namespace {
constexpr int kAvatarSize = 40;
constexpr int kCoverThumbW = 88;
constexpr int kCoverThumbH = 66; // 4:3

QString normalizeHttpsUrl(QString url)
{
    if (url.startsWith("http://", Qt::CaseInsensitive)) {
        url.replace(0, 7, "https://");
    }
    return url;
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
        cancelPendingStopDelay();
        lastStreamResult_ = StartLiveResult{};
        currentCover_ = CoverInfo{};
        loadedAvatarUrl_.clear();
        loadedCoverUrl_.clear();
        liveService_->setLiveState(false);
        hideSearchPopup();
        refreshSummaryUi();
        if (userService_->isLoggedIn()) {
            onSyncRoomProfileClicked();
            refreshCoverInfo();
        }
    });

    connect(liveService_, &LiveService::liveStateChanged, this, [this](bool live) {
        if (live) {
            hideSearchPopup();
        }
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

void BiliLiveDock::resizeEvent(QResizeEvent *event)
{
    QWidget::resizeEvent(event);
    if (areaSearchResults_ && areaSearchResults_->isVisible()) {
        repositionSearchPopup();
    }
}

void BiliLiveDock::mousePressEvent(QMouseEvent *event)
{
    if (areaSearchResults_ && areaSearchResults_->isVisible() && areaSearchEdit_) {
        const QPoint pos = event->position().toPoint();
        const QRect searchRect(areaSearchEdit_->mapTo(this, QPoint(0, 0)), areaSearchEdit_->size());
        if (!areaSearchResults_->geometry().contains(pos) && !searchRect.contains(pos)) {
            hideSearchPopup();
        }
    }
    QWidget::mousePressEvent(event);
}

bool BiliLiveDock::eventFilter(QObject *watched, QEvent *event)
{
    if (watched == areaSearchEdit_ && event && event->type() == QEvent::KeyPress) {
        auto *ke = static_cast<QKeyEvent *>(event);
        if (areaSearchResults_->isVisible() && areaSearchResults_->count() > 0) {
            if (ke->key() == Qt::Key_Down) {
                const int next = qMin(areaSearchResults_->currentRow() + 1, areaSearchResults_->count() - 1);
                areaSearchResults_->setCurrentRow(next < 0 ? 0 : next);
                return true;
            }
            if (ke->key() == Qt::Key_Up) {
                const int prev = qMax(areaSearchResults_->currentRow() - 1, 0);
                areaSearchResults_->setCurrentRow(prev);
                return true;
            }
            if (ke->key() == Qt::Key_Return || ke->key() == Qt::Key_Enter) {
                if (auto *item = areaSearchResults_->currentItem()) {
                    onSearchResultActivated(item);
                }
                return true;
            }
            if (ke->key() == Qt::Key_Escape) {
                areaSearchEdit_->clear();
                return true;
            }
        }
    }
    return QWidget::eventFilter(watched, event);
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
    connect(scrollArea->verticalScrollBar(), &QScrollBar::valueChanged, this, [this]() {
        if (areaSearchResults_ && areaSearchResults_->isVisible()) {
            repositionSearchPopup();
        }
    });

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

    // 1. 顶部账号栏（头像 + 信息 + 状态徽章）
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

    sectionDivider_ = makeDivider();
    root->addWidget(sectionDivider_);

    // 1.5 方案 A：紧凑横排封面卡片（左侧 4:3 缩略图 + 右侧审核状态与「封面管理」按钮）
    coverSection_ = new QWidget(container);
    coverSection_->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    coverSection_->setAutoFillBackground(false);
    auto *coverRow = new QHBoxLayout(coverSection_);
    coverRow->setContentsMargins(0, 0, 0, 0);
    coverRow->setSpacing(10);

    coverThumbLabel_ = new QLabel(coverSection_);
    coverThumbLabel_->setFixedSize(kCoverThumbW, kCoverThumbH);
    coverThumbLabel_->setAlignment(Qt::AlignCenter);
    setCoverThumbPixmap(QPixmap());

    auto *coverMetaCol = new QVBoxLayout();
    coverMetaCol->setContentsMargins(0, 0, 0, 0);
    coverMetaCol->setSpacing(6);

    coverStatusLabel_ = new QLabel(QStringLiteral("封面状态: 未获取"), coverSection_);
    coverStatusLabel_->setWordWrap(true);
    coverStatusLabel_->setMinimumWidth(0);
    coverStatusLabel_->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);

    coverMgrBtn_ = new QPushButton(QStringLiteral("封面管理"), coverSection_);
    coverMgrBtn_->setMinimumWidth(0);
    coverMgrBtn_->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
    connect(coverMgrBtn_, &QPushButton::clicked, this, &BiliLiveDock::onManageCoverClicked);

    coverMetaCol->addWidget(coverStatusLabel_);
    coverMetaCol->addWidget(coverMgrBtn_);
    coverMetaCol->addStretch(1);

    coverRow->addWidget(coverThumbLabel_, 0, Qt::AlignTop);
    coverRow->addLayout(coverMetaCol, 1);
    root->addWidget(coverSection_);

    // 2A. 直播间配置区（未开播时直接展示在首页）
    editSection_ = new QWidget(container);
    editSection_->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    editSection_->setAutoFillBackground(false);
    auto *editLayout = new QVBoxLayout(editSection_);
    editLayout->setContentsMargins(0, 0, 0, 0);
    editLayout->setSpacing(6);

    auto *titleRow = new QHBoxLayout();
    titleRow->setSpacing(6);
    titleEdit_ = new QLineEdit(editSection_);
    titleEdit_->setMinimumWidth(0);
    titleEdit_->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
    titleEdit_->setPlaceholderText(QStringLiteral("输入直播标题..."));
    updateTitleBtn_ = new QPushButton(QStringLiteral("更新"), editSection_);
    updateTitleBtn_->setSizePolicy(QSizePolicy::Minimum, QSizePolicy::Fixed);
    connect(updateTitleBtn_, &QPushButton::clicked, this, &BiliLiveDock::onUpdateTitleClicked);
    titleRow->addWidget(titleEdit_, 1);
    titleRow->addWidget(updateTitleBtn_);

    auto *annRow = new QHBoxLayout();
    annRow->setSpacing(6);
    announcementEdit_ = new QLineEdit(editSection_);
    announcementEdit_->setMinimumWidth(0);
    announcementEdit_->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
    announcementEdit_->setMaxLength(60);
    announcementEdit_->setPlaceholderText(QStringLiteral("主播公告（最多60字，留空隐藏）"));
    updateAnnouncementBtn_ = new QPushButton(QStringLiteral("更新"), editSection_);
    updateAnnouncementBtn_->setSizePolicy(QSizePolicy::Minimum, QSizePolicy::Fixed);
    connect(updateAnnouncementBtn_, &QPushButton::clicked, this, &BiliLiveDock::onUpdateAnnouncementClicked);
    annRow->addWidget(announcementEdit_, 1);
    annRow->addWidget(updateAnnouncementBtn_);

    areaSearchEdit_ = new QLineEdit(editSection_);
    areaSearchEdit_->setMinimumWidth(0);
    areaSearchEdit_->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
    areaSearchEdit_->setClearButtonEnabled(true);
    areaSearchEdit_->setPlaceholderText(QStringLiteral("搜索分区（中文 / 拼音，↑↓回车）..."));
    areaSearchEdit_->installEventFilter(this);
    connect(areaSearchEdit_, &QLineEdit::textChanged, this, &BiliLiveDock::onAreaSearchChanged);

    auto *areaRow = new QHBoxLayout();
    areaRow->setSpacing(6);
    parentAreaCombo_ = new QComboBox(editSection_);
    parentAreaCombo_->setMinimumWidth(0);
    parentAreaCombo_->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
    parentAreaCombo_->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    parentAreaCombo_->setMinimumContentsLength(3);

    subAreaCombo_ = new QComboBox(editSection_);
    subAreaCombo_->setMinimumWidth(0);
    subAreaCombo_->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
    subAreaCombo_->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    subAreaCombo_->setMinimumContentsLength(3);

    updateAreaBtn_ = new QPushButton(QStringLiteral("更新"), editSection_);
    updateAreaBtn_->setSizePolicy(QSizePolicy::Minimum, QSizePolicy::Fixed);
    connect(parentAreaCombo_, QOverload<int>::of(&QComboBox::currentIndexChanged), this, &BiliLiveDock::onParentAreaChanged);
    connect(updateAreaBtn_, &QPushButton::clicked, this, &BiliLiveDock::onUpdateAreaClicked);
    areaRow->addWidget(parentAreaCombo_, 1);
    areaRow->addWidget(subAreaCombo_, 1);
    areaRow->addWidget(updateAreaBtn_);

    syncProfileBtn_ = new QPushButton(QStringLiteral("从 B 站同步房间信息"), editSection_);
    syncProfileBtn_->setMinimumWidth(0);
    syncProfileBtn_->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
    connect(syncProfileBtn_, &QPushButton::clicked, this, &BiliLiveDock::onSyncRoomProfileClicked);

    editLayout->addWidget(new QLabel(QStringLiteral("直播标题"), editSection_));
    editLayout->addLayout(titleRow);
    editLayout->addWidget(new QLabel(QStringLiteral("主播公告"), editSection_));
    editLayout->addLayout(annRow);
    editLayout->addWidget(new QLabel(QStringLiteral("直播分区"), editSection_));
    editLayout->addWidget(areaSearchEdit_);
    editLayout->addLayout(areaRow);
    editLayout->addWidget(syncProfileBtn_);
    root->addWidget(editSection_);

    // 2B. 开播后的只读预览区（不展示修改控件）
    previewSection_ = new QWidget(container);
    previewSection_->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    previewSection_->setAutoFillBackground(false);
    auto *previewLayout = new QVBoxLayout(previewSection_);
    previewLayout->setContentsMargins(0, 0, 0, 0);
    previewLayout->setSpacing(5);

    auto makeInfoLabel = [this]() {
        auto *lbl = new QLabel(previewSection_);
        lbl->setWordWrap(true);
        lbl->setMinimumWidth(0);
        lbl->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
        return lbl;
    };

    titleValueLabel_ = makeInfoLabel();
    areaValueLabel_ = makeInfoLabel();
    announcementValueLabel_ = makeInfoLabel();
    protocolValueLabel_ = makeInfoLabel();
    liveEditHintLabel_ = makeInfoLabel();

    previewLayout->addWidget(titleValueLabel_);
    previewLayout->addWidget(areaValueLabel_);
    previewLayout->addWidget(announcementValueLabel_);
    previewLayout->addWidget(protocolValueLabel_);
    previewLayout->addWidget(liveEditHintLabel_);
    root->addWidget(previewSection_);

    root->addWidget(makeDivider());

    // 3. 主操作：开播 / 停播按钮
    toggleLiveBtn_ = new QPushButton(QStringLiteral("▶ 开始直播"), container);
    toggleLiveBtn_->setMinimumHeight(36);
    toggleLiveBtn_->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
    connect(toggleLiveBtn_, &QPushButton::clicked, this, &BiliLiveDock::onToggleLiveClicked);
    root->addWidget(toggleLiveBtn_);

    // 4. 二级窗口入口：联动与推流设置 / 账号管理
    auto *toolRow = new QHBoxLayout();
    toolRow->setSpacing(6);

    settingsBtn_ = new QPushButton(QStringLiteral("联动设置"), container);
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

    // 浮层分区搜索候选列表（挂在 Dock 顶层，不挤压布局）
    areaSearchResults_ = new QListWidget(this);
    areaSearchResults_->setVisible(false);
    areaSearchResults_->setUniformItemSizes(true);
    areaSearchResults_->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    areaSearchResults_->setFrameShape(QFrame::StyledPanel);
    connect(areaSearchResults_, &QListWidget::itemClicked, this, &BiliLiveDock::onSearchResultActivated);
    connect(areaSearchResults_, &QListWidget::itemActivated, this, &BiliLiveDock::onSearchResultActivated);
}

void BiliLiveDock::loadInitialState()
{
    userService_->initFromConfig();
    refreshSummaryUi();
    updateLiveButtonUi();

    liveService_->fetchPartitions([this](bool ok, const QVector<AreaCategory> &, const QString &err) {
        if (!ok) {
            setStatus(QStringLiteral("分区加载失败: %1").arg(err), true);
            return;
        }
        const AccountInfo acc = userService_->currentAccount();
        populatePartitions(acc.lastParentAreaName, acc.lastSubAreaName);
    });

    if (userService_->isLoggedIn()) {
        userService_->refreshCurrentUser([this](bool ok, const AccountInfo &, const QString &err) {
            if (!ok) {
                setStatus(err, true);
                return;
            }
            refreshSummaryUi();
            onSyncRoomProfileClicked();
            refreshCoverInfo();
        });
    }
}

void BiliLiveDock::populatePartitions(const QString &selectParent, const QString &selectSub)
{
    const auto &allCats = liveService_->cachedPartitions();
    if (allCats.isEmpty()) return;

    parentAreaCombo_->blockSignals(true);
    parentAreaCombo_->clear();
    for (const auto &cat : allCats) {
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

void BiliLiveDock::repositionSearchPopup()
{
    if (!areaSearchResults_ || !areaSearchEdit_) return;
    const QPoint topLeft = areaSearchEdit_->mapTo(this, QPoint(0, areaSearchEdit_->height() + 2));
    const int itemCount = qMax(1, areaSearchResults_->count());
    const int rowH = areaSearchResults_->sizeHintForRow(0) > 0 ? areaSearchResults_->sizeHintForRow(0) : 26;
    const int maxAvailH = qMax(80, height() - topLeft.y() - 10);
    const int desiredH = qMin(itemCount * rowH + 8, qMin(190, maxAvailH));
    areaSearchResults_->setGeometry(topLeft.x(), topLeft.y(), areaSearchEdit_->width(), desiredH);
    areaSearchResults_->raise();
}

void BiliLiveDock::hideSearchPopup()
{
    if (areaSearchResults_) {
        areaSearchResults_->setVisible(false);
    }
}

void BiliLiveDock::onAreaSearchChanged(const QString &rawKeyword)
{
    const QString keyword = rawKeyword.trimmed();
    areaSearchResults_->clear();

    if (keyword.isEmpty()) {
        hideSearchPopup();
        return;
    }

    struct MatchItem {
        int score = 100;
        QString parentName;
        QString subName;
    };
    QVector<MatchItem> matches;

    const auto &allCats = liveService_->cachedPartitions();
    for (const auto &cat : allCats) {
        const bool parentExact = (cat.name.compare(keyword, Qt::CaseInsensitive) == 0);
        const bool parentContains = cat.name.contains(keyword, Qt::CaseInsensitive);
        for (const auto &sub : cat.subAreas) {
            int score = -1;
            if (sub.name.compare(keyword, Qt::CaseInsensitive) == 0) {
                score = 0;
            } else if (sub.name.startsWith(keyword, Qt::CaseInsensitive)) {
                score = 1;
            } else if (sub.name.contains(keyword, Qt::CaseInsensitive)) {
                score = 2;
            } else if (!sub.pinyin.isEmpty() && sub.pinyin.startsWith(keyword, Qt::CaseInsensitive)) {
                score = 3;
            } else if (!sub.pinyin.isEmpty() && sub.pinyin.contains(keyword, Qt::CaseInsensitive)) {
                score = 4;
            } else if (parentExact) {
                score = 5;
            } else if (parentContains) {
                score = 6;
            }

            if (score >= 0) {
                matches.push_back({score, cat.name, sub.name});
            }
        }
    }

    std::stable_sort(matches.begin(), matches.end(), [](const MatchItem &a, const MatchItem &b) {
        if (a.score != b.score) return a.score < b.score;
        return a.subName.size() < b.subName.size();
    });

    if (matches.isEmpty()) {
        auto *emptyItem = new QListWidgetItem(QStringLiteral("未找到匹配“%1”的分区").arg(keyword), areaSearchResults_);
        emptyItem->setFlags(Qt::NoItemFlags);
        repositionSearchPopup();
        areaSearchResults_->setVisible(true);
        return;
    }

    const int maxShow = qMin(static_cast<int>(matches.size()), 50);
    for (int i = 0; i < maxShow; ++i) {
        const auto &m = matches[i];
        auto *item = new QListWidgetItem(QStringLiteral("%1  —  %2").arg(m.subName, m.parentName), areaSearchResults_);
        item->setData(Qt::UserRole, m.parentName);
        item->setData(Qt::UserRole + 1, m.subName);
    }
    areaSearchResults_->setCurrentRow(0);
    repositionSearchPopup();
    areaSearchResults_->setVisible(true);
}

void BiliLiveDock::onSearchResultActivated(QListWidgetItem *item)
{
    if (!item || !(item->flags() & Qt::ItemIsEnabled)) {
        return;
    }
    const QString parentName = item->data(Qt::UserRole).toString();
    const QString subName = item->data(Qt::UserRole + 1).toString();
    if (parentName.isEmpty() || subName.isEmpty()) {
        return;
    }

    populatePartitions(parentName, subName);
    areaSearchEdit_->blockSignals(true);
    areaSearchEdit_->clear();
    areaSearchEdit_->blockSignals(false);
    areaSearchResults_->clear();
    hideSearchPopup();
    setStatus(QStringLiteral("已选中分区: %1 · %2（点击「更新」同步到 B 站）").arg(parentName, subName));
}

void BiliLiveDock::onParentAreaChanged(int index)
{
    subAreaCombo_->clear();
    const auto &allCats = liveService_->cachedPartitions();
    if (index < 0 || index >= allCats.size()) return;
    for (const auto &sub : allCats[index].subAreas) {
        subAreaCombo_->addItem(sub.name, sub.id);
    }
}

void BiliLiveDock::setAvatarPixmap(const QPixmap &src)
{
    avatarLabel_->setPixmap(ui::makeCircularAvatar(src, kAvatarSize, devicePixelRatioF()));
}

void BiliLiveDock::setCoverThumbPixmap(const QPixmap &src)
{
    coverThumbLabel_->setPixmap(ui::makeRoundedCover(src, kCoverThumbW, kCoverThumbH, 4, devicePixelRatioF()));
}

void BiliLiveDock::loadCoverThumbAsync(const QString &coverUrl)
{
    const QString normalized = normalizeHttpsUrl(coverUrl);
    if (normalized.isEmpty()) {
        loadedCoverUrl_.clear();
        setCoverThumbPixmap(QPixmap());
        return;
    }
    if (normalized == loadedCoverUrl_) {
        return;
    }
    loadedCoverUrl_ = normalized;
    apiClient_->downloadBytes(normalized, [this, normalized](bool ok, const QByteArray &bytes, const QString &) {
        if (!ok || normalized != loadedCoverUrl_) {
            return;
        }
        QPixmap pm;
        if (pm.loadFromData(bytes)) {
            setCoverThumbPixmap(pm);
        }
    });
}

void BiliLiveDock::refreshCoverInfo()
{
    if (!userService_->isLoggedIn()) return;
    liveService_->fetchCoverInfo([this](bool ok, const CoverInfo &info, const QString &) {
        if (!ok) return;
        currentCover_ = info;
        refreshSummaryUi();
    });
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
    const bool isLive = liveService_->isLive();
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

        if (!titleEdit_->hasFocus()) {
            titleEdit_->setText(acc.lastTitle);
        }
        if (!announcementEdit_->hasFocus()) {
            announcementEdit_->setText(acc.lastAnnouncement);
        }
        if (parentAreaCombo_->count() == 0 && !liveService_->cachedPartitions().isEmpty()) {
            populatePartitions(acc.lastParentAreaName, acc.lastSubAreaName);
        }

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

        liveEditHintLabel_->setText(
            QStringLiteral("<span style='color:%1;font-size:11px;'>* 修改分区需要下播后进行；直播中可在封面管理上传新封面提交审核</span>").arg(muted));

        loadCoverThumbAsync(currentCover_.url);
        QString auditText = QStringLiteral("未获取");
        QString auditColor = muted;
        if (currentCover_.isValid()) {
            if (currentCover_.auditStatus == 1) {
                auditText = QStringLiteral("已通过");
                auditColor = QStringLiteral("#68d391");
            } else if (currentCover_.auditStatus == 0) {
                auditText = QStringLiteral("审核中");
                auditColor = QStringLiteral("#f6ad55");
            } else if (currentCover_.auditStatus == -1 || currentCover_.auditStatus == 2) {
                auditText = currentCover_.auditReason.isEmpty()
                                ? QStringLiteral("未通过")
                                : QStringLiteral("未通过 (%1)").arg(currentCover_.auditReason);
                auditColor = QStringLiteral("#fc8181");
            } else {
                auditText = QStringLiteral("已设置");
            }
        }
        coverStatusLabel_->setText(
            QStringLiteral("<span style='color:%1;font-size:11px;'>封面:</span> <span style='color:%2;font-size:11px;'>%3</span>")
                .arg(muted, auditColor, auditText.toHtmlEscaped()));
    } else {
        accountLabel_->setText(QStringLiteral("未登录<br/><span style='color:%1;font-size:11px;'>请扫码登录 B 站账号</span>").arg(muted));
        titleEdit_->clear();
        announcementEdit_->clear();
        loadAvatarAsync(QString());
        loadCoverThumbAsync(QString());
    }

    if (isLive) {
        liveBadgeLabel_->setText(QStringLiteral("直播中"));
        liveBadgeLabel_->setStyleSheet("background: #c0392b; color: #ffffff; border-radius: 4px; padding: 2px 6px; font-weight: bold; font-size: 11px;");
    } else {
        liveBadgeLabel_->setText(QStringLiteral("未开播"));
        liveBadgeLabel_->setStyleSheet(QStringLiteral("background: %1; color: %2; border-radius: 4px; padding: 2px 6px; font-size: 11px;")
                                           .arg(palette().color(QPalette::Button).name(), muted));
    }

    loginBtn_->setVisible(!loggedIn);
    sectionDivider_->setVisible(loggedIn);
    coverSection_->setVisible(loggedIn);
    coverMgrBtn_->setEnabled(loggedIn && !busy_);
    editSection_->setVisible(loggedIn && !isLive);
    editSection_->setEnabled(loggedIn && !isLive && !busy_);
    previewSection_->setVisible(loggedIn && isLive);
    settingsBtn_->setEnabled(loggedIn && !busy_);
    settingsBtn_->setVisible(loggedIn);
    accountMgrBtn_->setVisible(loggedIn || !userService_->allAccounts().isEmpty());
    toggleLiveBtn_->setEnabled(loggedIn && !busy_);
}

void BiliLiveDock::updateLiveButtonUi()
{
    if (stopDelayTimer_ && stopDelayTimer_->isActive() && stopDelayRemainingSec_ > 0) {
        toggleLiveBtn_->setText(QStringLiteral("■ 立即关播 (%1s)").arg(stopDelayRemainingSec_));
        toggleLiveBtn_->setStyleSheet("QPushButton { background-color: #c96f1e; color: #ffffff; font-weight: bold; }");
    } else if (liveService_->isLive()) {
        toggleLiveBtn_->setText(QStringLiteral("■ 停止直播"));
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
    coverMgrBtn_->setEnabled(loggedIn && !busy_);
    editSection_->setEnabled(loggedIn && !liveService_->isLive() && !busy_);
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
    AccountDialog dlg(userService_, authService_, apiClient_, this);
    dlg.exec();
    refreshSummaryUi();
}

void BiliLiveDock::onManageCoverClicked()
{
    if (!userService_->isLoggedIn()) return;
    CoverManagerDialog dlg(liveService_, apiClient_, liveService_->isLive(), this);
    connect(&dlg, &CoverManagerDialog::coverUpdated, this, [this]() {
        loadedCoverUrl_.clear();
        refreshCoverInfo();
    });
    dlg.exec();
}

void BiliLiveDock::onOpenSettingsClicked()
{
    if (!userService_->isLoggedIn()) return;
    RoomSettingsDialog dlg(userService_, liveService_, obsBridge_, lastStreamResult_, this);
    connect(&dlg, &RoomSettingsDialog::profileOrSettingsUpdated, this, &BiliLiveDock::refreshSummaryUi);
    dlg.exec();
    refreshSummaryUi();
}

void BiliLiveDock::onSyncRoomProfileClicked()
{
    if (!userService_->isLoggedIn()) return;
    setStatus(QStringLiteral("正在同步房间信息..."));
    refreshCoverInfo();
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
        refreshSummaryUi();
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
    setStatus(QStringLiteral("正在更新直播标题..."));
    liveService_->updateTitle(title, [this](bool ok, const QString &msg) {
        setStatus(msg, !ok);
        if (ok) refreshSummaryUi();
    });
}

void BiliLiveDock::onUpdateAnnouncementClicked()
{
    setStatus(QStringLiteral("正在更新主播公告..."));
    liveService_->updateAnnouncement(announcementEdit_->text().trimmed(), [this](bool ok, const QString &msg) {
        setStatus(msg, !ok);
        if (ok) refreshSummaryUi();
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
    setStatus(QStringLiteral("正在更新直播分区..."));
    liveService_->updateArea(pName, sName, [this](bool ok, const QString &msg) {
        setStatus(msg, !ok);
        if (ok) refreshSummaryUi();
    });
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
    if (!userService_->isLoggedIn()) return;

    hideSearchPopup();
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
