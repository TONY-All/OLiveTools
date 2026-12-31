#pragma once

#include <QMap>
#include <QString>
#include <QVector>

#include "core/models.hpp"

namespace olivetools {

class ConfigStore {
public:
    explicit ConfigStore(QString configFilePath);

    bool load();
    bool save() const;

    QString currentUid() const { return currentUid_; }
    void setCurrentUid(const QString &uid) { currentUid_ = uid; }

    bool hasAccount(const QString &uid) const { return accounts_.contains(uid); }
    AccountInfo account(const QString &uid) const { return accounts_.value(uid); }
    AccountInfo currentAccount() const;
    QVector<AccountInfo> allAccounts() const;

    void upsertAccount(const AccountInfo &account);
    void removeAccount(const QString &uid);

    AppSettings settings() const { return settings_; }
    void setSettings(const AppSettings &settings) { settings_ = settings; }

private:
    QString configFilePath_;
    QString currentUid_;
    QMap<QString, AccountInfo> accounts_;
    AppSettings settings_;
};

} // namespace olivetools
