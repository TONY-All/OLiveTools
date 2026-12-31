#include "ui/account_dialog.hpp"

#include <QHBoxLayout>
#include <QMessageBox>
#include <QVBoxLayout>

#include "core/auth_service.hpp"
#include "core/user_service.hpp"
#include "ui/qr_login_dialog.hpp"

namespace olivetools {

AccountDialog::AccountDialog(UserService *userService, AuthService *authService, QWidget *parent)
    : QDialog(parent), userService_(userService), authService_(authService)
{
    setWindowTitle(QStringLiteral("B站账号管理"));
    setModal(true);
    resize(340, 300);

    auto *layout = new QVBoxLayout(this);
    listWidget_ = new QListWidget(this);

    auto *btnRow = new QHBoxLayout();
    switchBtn_ = new QPushButton(QStringLiteral("切换为此账号"), this);
    logoutBtn_ = new QPushButton(QStringLiteral("退出登录"), this);
    auto *addBtn = new QPushButton(QStringLiteral("扫码添加账号"), this);

    connect(switchBtn_, &QPushButton::clicked, this, &AccountDialog::onSwitchClicked);
    connect(logoutBtn_, &QPushButton::clicked, this, &AccountDialog::onLogoutClicked);
    connect(addBtn, &QPushButton::clicked, this, &AccountDialog::onAddAccountClicked);
    connect(listWidget_, &QListWidget::itemDoubleClicked, this, [this]() { onSwitchClicked(); });

    btnRow->addWidget(switchBtn_);
    btnRow->addWidget(logoutBtn_);
    btnRow->addWidget(addBtn);

    layout->addWidget(listWidget_);
    layout->addLayout(btnRow);

    reloadList();
}

void AccountDialog::reloadList()
{
    listWidget_->clear();
    const QString curUid = userService_->currentAccount().uid;
    const auto accounts = userService_->allAccounts();
    for (const auto &acc : accounts) {
        QString label = QStringLiteral("%1 (UID: %2 | 房间: %3)").arg(acc.uname, acc.uid, acc.roomId);
        if (acc.uid == curUid) {
            label = QStringLiteral("★ [当前] ") + label;
        }
        auto *item = new QListWidgetItem(label, listWidget_);
        item->setData(Qt::UserRole, acc.uid);
        if (acc.uid == curUid) {
            listWidget_->setCurrentItem(item);
        }
    }
    const bool hasItems = listWidget_->count() > 0;
    switchBtn_->setEnabled(hasItems);
    logoutBtn_->setEnabled(hasItems);
}

void AccountDialog::onSwitchClicked()
{
    auto *item = listWidget_->currentItem();
    if (!item) return;
    const QString uid = item->data(Qt::UserRole).toString();
    if (userService_->switchAccount(uid)) {
        reloadList();
        accept();
    }
}

void AccountDialog::onLogoutClicked()
{
    auto *item = listWidget_->currentItem();
    if (!item) return;
    const QString uid = item->data(Qt::UserRole).toString();
    if (QMessageBox::question(this, QStringLiteral("确认退出"), QStringLiteral("确定要移除该账号的本地登录信息吗？")) !=
        QMessageBox::Yes) {
        return;
    }
    userService_->logoutAccount(uid);
    reloadList();
}

void AccountDialog::onAddAccountClicked()
{
    QrLoginDialog dlg(authService_, this);
    if (dlg.exec() == QDialog::Accepted) {
        reloadList();
        accept();
    }
}

} // namespace olivetools
