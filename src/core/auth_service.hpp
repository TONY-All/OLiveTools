#pragma once

#include <QObject>
#include <QString>

#include <functional>

#include "core/models.hpp"

namespace olivetools {

class BiliApiClient;
class UserService;

enum class QrLoginStatus {
    WaitingScan,     // 86101
    ScannedWaiting,  // 86090
    Expired,         // 86038
    Success,         // 0
    Error,
};

class AuthService : public QObject {
    Q_OBJECT

public:
    using QrcodeCallback = std::function<void(bool ok, const QString &qrUrl, const QString &qrcodeKey, const QString &error)>;
    using PollStatusCallback = std::function<void(QrLoginStatus status, const QString &message, const AccountInfo &account)>;

    AuthService(BiliApiClient *api, UserService *userService, QObject *parent = nullptr);

    void generateQrcode(QrcodeCallback cb);
    void pollQrcode(const QString &qrcodeKey, PollStatusCallback cb);

private:
    BiliApiClient *api_ = nullptr;
    UserService *userService_ = nullptr;
};

} // namespace olivetools
