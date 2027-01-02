#pragma once

#include <QComboBox>
#include <QEvent>
#include <QFrame>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMouseEvent>
#include <QPixmap>
#include <QPushButton>
#include <QResizeEvent>
#include <QString>
#include <QTimer>
#include <QWidget>

#include <memory>

#include "core/models.hpp"

namespace olivetools {

class AuthService;
class BiliApiClient;
class ConfigStore;
class LiveService;
class ObsStreamBridge;
class UserService;

class BiliLiveDock : public QWidget {
    Q_OBJECT

public:
    explicit BiliLiveDock(const QString &configPath, QWidget *parent = nullptr);
    ~BiliLiveDock() override;

protected:
    void changeEvent(QEvent *event) override;
    bool eventFilter(QObject *watched, QEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;

private slots:
    void onLoginClicked();
    void onManageAccountClicked();
    void onManageCoverClicked();
    void onOpenSettingsClicked();
    void onSyncRoomProfileClicked();
    void onUpdateTitleClicked();
    void onUpdateAnnouncementClicked();
    void onUpdateAreaClicked();
    void onAreaSearchChanged(const QString &keyword);
    void onSearchResultActivated(QListWidgetItem *item);
    void onParentAreaChanged(int index);
    void onToggleLiveClicked();

    void onObsStreamingStopped();
    void onObsExiting();

private:
    void buildUi();
    void loadInitialState();
    void refreshSummaryUi();
    void populatePartitions(const QString &selectParent, const QString &selectSub);
    void repositionSearchPopup();
    void hideSearchPopup();
    void loadAvatarAsync(const QString &faceUrl);
    void setAvatarPixmap(const QPixmap &src);
    void refreshCoverInfo();
    void loadCoverThumbAsync(const QString &coverUrl);
    void setCoverThumbPixmap(const QPixmap &src);
    void updateLiveButtonUi();
    void setBusy(bool busy);
    void setStatus(const QString &text, bool isError = false);
    QString mutedTextHex() const;
    void performStartLiveFlow();
    void scheduleDelayedStopLive(int delaySeconds);
    void cancelPendingStopDelay();
    void executeStopLiveNow();

    static QString protocolDisplayName(StreamProtocol proto);
    StreamEndpoint selectEndpointForProtocol(
        StreamProtocol proto,
        StreamProtocol *actualProtoOut = nullptr,
        bool *fellBackFromProprietarySrt = nullptr) const;

    std::unique_ptr<ConfigStore> configStore_;
    BiliApiClient *apiClient_ = nullptr;
    UserService *userService_ = nullptr;
    AuthService *authService_ = nullptr;
    LiveService *liveService_ = nullptr;
    ObsStreamBridge *obsBridge_ = nullptr;

    StartLiveResult lastStreamResult_;
    CoverInfo currentCover_;
    QString loadedAvatarUrl_;
    QString loadedCoverUrl_;
    bool busy_ = false;
    bool stoppingViaPlugin_ = false;
    QTimer *stopDelayTimer_ = nullptr;
    int stopDelayRemainingSec_ = 0;

    // 1. Account summary
    QLabel *avatarLabel_ = nullptr;
    QLabel *accountLabel_ = nullptr;
    QLabel *liveBadgeLabel_ = nullptr;
    QPushButton *loginBtn_ = nullptr;

    QFrame *sectionDivider_ = nullptr;

    // 1.5 Compact cover row (Plan A: 88x66 4:3 thumbnail + audit status + 封面管理 button)
    QWidget *coverSection_ = nullptr;
    QLabel *coverThumbLabel_ = nullptr;
    QLabel *coverStatusLabel_ = nullptr;
    QPushButton *coverMgrBtn_ = nullptr;

    // 2A. Editable room config (shown when logged in and NOT live)
    QWidget *editSection_ = nullptr;
    QLineEdit *titleEdit_ = nullptr;
    QPushButton *updateTitleBtn_ = nullptr;
    QLineEdit *announcementEdit_ = nullptr;
    QPushButton *updateAnnouncementBtn_ = nullptr;
    QLineEdit *areaSearchEdit_ = nullptr;
    QListWidget *areaSearchResults_ = nullptr;
    QComboBox *parentAreaCombo_ = nullptr;
    QComboBox *subAreaCombo_ = nullptr;
    QPushButton *updateAreaBtn_ = nullptr;
    QPushButton *syncProfileBtn_ = nullptr;

    // 2B. Read-only live preview (shown when logged in and LIVE)
    QWidget *previewSection_ = nullptr;
    QLabel *titleValueLabel_ = nullptr;
    QLabel *areaValueLabel_ = nullptr;
    QLabel *announcementValueLabel_ = nullptr;
    QLabel *protocolValueLabel_ = nullptr;
    QLabel *liveEditHintLabel_ = nullptr;

    // 3. Actions
    QPushButton *toggleLiveBtn_ = nullptr;
    QPushButton *settingsBtn_ = nullptr;
    QPushButton *accountMgrBtn_ = nullptr;

    // 4. Status line
    QLabel *statusLabel_ = nullptr;
};

} // namespace olivetools
