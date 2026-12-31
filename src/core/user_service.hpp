#pragma once

#include <QMap>
#include <QObject>
#include <QString>
#include <QVector>

#include <functional>

#include "core/models.hpp"

namespace olivetools {

class BiliApiClient;
class ConfigStore;

class UserService : public QObject {
    Q_OBJECT

public:
    using AccountCallback = std::function<void(bool ok, const AccountInfo &account, const QString &error)>;

    UserService(BiliApiClient *api, ConfigStore *store, QObject *parent = nullptr);

    bool initFromConfig();

    bool isLoggedIn() const { return currentAccount_.isValid(); }
    AccountInfo currentAccount() const { return currentAccount_; }
    QVector<AccountInfo> allAccounts() const;
    AppSettings settings() const;
    void saveSettings(const AppSettings &settings);

    void completeLoginWithCookies(const QMap<QString, QString> &cookies, AccountCallback cb);
    void refreshCurrentUser(AccountCallback cb);

    bool switchAccount(const QString &uid);
    bool logoutAccount(const QString &uid);

    void updateCurrentRoomFields(
        const QString &title,
        const QString &announcement,
        const QString &areaId,
        const QString &parentAreaName,
        const QString &subAreaName);

signals:
    void accountChanged(const olivetools::AccountInfo &account);

private:
    void applyAccountToClient(const AccountInfo &acc);

    BiliApiClient *api_ = nullptr;
    ConfigStore *store_ = nullptr;
    AccountInfo currentAccount_;
};

} // namespace olivetools
