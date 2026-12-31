#pragma once

#include <QDialog>
#include <QListWidget>
#include <QPushButton>

namespace olivetools {

class AuthService;
class BiliApiClient;
class UserService;

class AccountDialog : public QDialog {
    Q_OBJECT

public:
    AccountDialog(UserService *userService, AuthService *authService, BiliApiClient *apiClient, QWidget *parent = nullptr);

private slots:
    void reloadList();
    void onSwitchClicked();
    void onLogoutClicked();
    void onAddAccountClicked();

private:
    UserService *userService_ = nullptr;
    AuthService *authService_ = nullptr;
    BiliApiClient *apiClient_ = nullptr;
    QListWidget *listWidget_ = nullptr;
    QPushButton *switchBtn_ = nullptr;
    QPushButton *logoutBtn_ = nullptr;
};

} // namespace olivetools
