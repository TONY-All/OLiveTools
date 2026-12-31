#pragma once

#include <QDialog>
#include <QLabel>
#include <QPushButton>
#include <QString>
#include <QTimer>

#include "core/models.hpp"

namespace olivetools {

class AuthService;

class QrLoginDialog : public QDialog {
    Q_OBJECT

public:
    explicit QrLoginDialog(AuthService *authService, QWidget *parent = nullptr);
    ~QrLoginDialog() override;

    AccountInfo loggedInAccount() const { return loggedInAccount_; }

private slots:
    void requestNewQrcode();
    void pollOnce();

private:
    AuthService *authService_ = nullptr;
    QLabel *qrLabel_ = nullptr;
    QLabel *statusLabel_ = nullptr;
    QPushButton *refreshBtn_ = nullptr;
    QTimer *pollTimer_ = nullptr;
    QString qrcodeKey_;
    bool pollingInFlight_ = false;
    AccountInfo loggedInAccount_;
};

} // namespace olivetools
