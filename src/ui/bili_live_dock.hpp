#pragma once

#include <QEvent>
#include <QFrame>
#include <QLabel>
#include <QPixmap>
#include <QPushButton>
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

private slots:
    void onLoginClicked();
    void onManageAccountClicked();
    void onOpenSettingsClicked();
    void onToggleLiveClicked();

    void onObsStreamingStopped();
    void onObsExiting();

private:
    void buildUi();
    void loadInitialState();
    void refreshSummaryUi();
    void loadAvatarAsync(const QString &faceUrl);
    void setAvatarPixmap(const QPixmap &src);
    void updateLiveButtonUi();
    void setBusy(bool busy);
    void setStatus(const QString &text, bool isError = false);
    QString mutedTextHex() const;
    void performStartLiveFlow();
    void scheduleDelayedStopLive(int delaySeconds);
    void cancelPendingStopDelay();
    void executeStopLiveNow();

    static QString protocolDisplayName(StreamProtocol proto);
    StreamEndpoint selectEndpointForProtocol(StreamProtocol proto, StreamProtocol *actualProtoOut = nullptr, bool *fellBackFromProprietarySrt = nullptr) const;

    std::unique_ptr<ConfigStore> configStore_;
    BiliApiClient *apiClient_ = nullptr;
    UserService *userService_ = nullptr;
    AuthService *authService_ = nullptr;
    LiveService *liveService_ = nullptr;
    ObsStreamBridge *obsBridge_ = nullptr;

    StartLiveResult lastStreamResult_;
    QString loadedAvatarUrl_;
    bool busy_ = false;
    bool stoppingViaPlugin_ = false;
    QTimer *stopDelayTimer_ = nullptr;
    int stopDelayRemainingSec_ = 0;

    // 1. Account summary
    QLabel *avatarLabel_ = nullptr;
    QLabel *accountLabel_ = nullptr;
    QLabel *liveBadgeLabel_ = nullptr;
    QPushButton *loginBtn_ = nullptr;

    // 2. Room info summary (read-only, flat OBS native section)
    QWidget *infoSection_ = nullptr;
    QFrame *infoDivider_ = nullptr;
    QLabel *titleValueLabel_ = nullptr;
    QLabel *areaValueLabel_ = nullptr;
    QLabel *announcementValueLabel_ = nullptr;
    QLabel *protocolValueLabel_ = nullptr;

    // 3. Secondary actions (popups) & Primary action
    QPushButton *settingsBtn_ = nullptr;
    QPushButton *accountMgrBtn_ = nullptr;
    QPushButton *toggleLiveBtn_ = nullptr;

    // 4. Status line
    QLabel *statusLabel_ = nullptr;
};

} // namespace olivetools
