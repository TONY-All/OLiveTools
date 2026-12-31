#pragma once

#include <QCheckBox>
#include <QComboBox>
#include <QDialog>
#include <QEvent>
#include <QGroupBox>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPushButton>
#include <QSpinBox>

#include "core/models.hpp"

namespace olivetools {

class LiveService;
class ObsStreamBridge;
class UserService;

class RoomSettingsDialog : public QDialog {
    Q_OBJECT

public:
    RoomSettingsDialog(
        UserService *userService,
        LiveService *liveService,
        ObsStreamBridge *obsBridge,
        const StartLiveResult &streamResult,
        QWidget *parent = nullptr);

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;

signals:
    void profileOrSettingsUpdated();

private slots:
    void onSyncRoomProfileClicked();
    void onUpdateTitleClicked();
    void onUpdateAnnouncementClicked();
    void onUpdateAreaClicked();
    void onAreaSearchChanged(const QString &keyword);
    void onSearchResultActivated(QListWidgetItem *item);
    void onParentAreaChanged(int index);
    void onSettingsChanged();
    void onProtocolChanged(int index);
    void onCopyServerClicked();
    void onCopyKeyClicked();
    void onToggleKeyVisibilityClicked();
    void onApplyToObsClicked();

private:
    void buildUi();
    void loadState();
    void populatePartitions(const QString &selectParent, const QString &selectSub);
    void repositionSearchPopup();
    void hideSearchPopup();
    void refreshStreamUi();
    void setStatus(const QString &text, bool isError = false);
    StreamEndpoint currentSelectedEndpoint() const;

    UserService *userService_ = nullptr;
    LiveService *liveService_ = nullptr;
    ObsStreamBridge *obsBridge_ = nullptr;
    StartLiveResult streamResult_;
    bool showStreamKey_ = false;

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

    QCheckBox *autoApplyObsCheck_ = nullptr;
    QCheckBox *autoStartObsCheck_ = nullptr;
    QComboBox *obsStopBehaviorCombo_ = nullptr;
    QSpinBox *stopDelaySpin_ = nullptr;
    QComboBox *protocolCombo_ = nullptr;

    QGroupBox *streamGroup_ = nullptr;
    QLineEdit *serverEdit_ = nullptr;
    QPushButton *copyServerBtn_ = nullptr;
    QLineEdit *keyEdit_ = nullptr;
    QPushButton *toggleKeyBtn_ = nullptr;
    QPushButton *copyKeyBtn_ = nullptr;
    QPushButton *applyObsBtn_ = nullptr;

    QLabel *statusLabel_ = nullptr;
};

} // namespace olivetools
