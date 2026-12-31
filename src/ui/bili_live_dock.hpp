#pragma once

#include <QCheckBox>
#include <QComboBox>
#include <QGroupBox>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QString>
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

private slots:
    void onLoginClicked();
    void onManageAccountClicked();
    void onSyncRoomProfileClicked();
    void onUpdateTitleClicked();
    void onUpdateAnnouncementClicked();
    void onUpdateAreaClicked();
    void onParentAreaChanged(int index);
    void onToggleLiveClicked();
    void onProtocolChanged(int index);
    void onCopyServerClicked();
    void onCopyKeyClicked();
    void onToggleKeyVisibilityClicked();
    void onApplyToObsClicked();
    void onSettingsChanged();

    void onObsStreamingStopped();
    void onObsExiting();

private:
    void buildUi();
    void loadInitialState();
    void refreshAccountUi();
    void refreshPartitionsUi(const QString &selectParent, const QString &selectSub);
    void refreshStreamUi();
    void updateLiveButtonUi();
    void setBusy(bool busy);
    void setStatus(const QString &text, bool isError = false);

    StreamEndpoint currentSelectedEndpoint() const;
    void performStartLiveFlow();

    std::unique_ptr<ConfigStore> configStore_;
    BiliApiClient *apiClient_ = nullptr;
    UserService *userService_ = nullptr;
    AuthService *authService_ = nullptr;
    LiveService *liveService_ = nullptr;
    ObsStreamBridge *obsBridge_ = nullptr;

    StartLiveResult lastStreamResult_;
    bool showStreamKey_ = false;
    bool busy_ = false;
    bool stoppingViaPlugin_ = false;

    // Account header
    QLabel *accountLabel_ = nullptr;
    QLabel *liveBadgeLabel_ = nullptr;
    QPushButton *loginBtn_ = nullptr;
    QPushButton *accountMgrBtn_ = nullptr;

    // Room config
    QGroupBox *roomGroup_ = nullptr;
    QLineEdit *titleEdit_ = nullptr;
    QPushButton *updateTitleBtn_ = nullptr;
    QLineEdit *announcementEdit_ = nullptr;
    QPushButton *updateAnnouncementBtn_ = nullptr;
    QComboBox *parentAreaCombo_ = nullptr;
    QComboBox *subAreaCombo_ = nullptr;
    QPushButton *updateAreaBtn_ = nullptr;
    QPushButton *syncProfileBtn_ = nullptr;

    // Linkage settings
    QGroupBox *linkageGroup_ = nullptr;
    QCheckBox *autoApplyObsCheck_ = nullptr;
    QCheckBox *autoStartObsCheck_ = nullptr;
    QComboBox *obsStopBehaviorCombo_ = nullptr;

    // Primary action
    QPushButton *toggleLiveBtn_ = nullptr;

    // Stream info
    QGroupBox *streamGroup_ = nullptr;
    QComboBox *protocolCombo_ = nullptr;
    QLineEdit *serverEdit_ = nullptr;
    QPushButton *copyServerBtn_ = nullptr;
    QLineEdit *keyEdit_ = nullptr;
    QPushButton *toggleKeyBtn_ = nullptr;
    QPushButton *copyKeyBtn_ = nullptr;
    QPushButton *applyObsBtn_ = nullptr;

    // Status line
    QLabel *statusLabel_ = nullptr;
};

} // namespace olivetools
