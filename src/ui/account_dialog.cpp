#include "ui/account_dialog.hpp"

#include <QHBoxLayout>
#include <QIcon>
#include <QMessageBox>
#include <QPointer>
#include <QVBoxLayout>

#include "core/auth_service.hpp"
#include "core/bili_api_client.hpp"
#include "core/user_service.hpp"
#include "ui/avatar_helper.hpp"
#include "ui/qr_login_dialog.hpp"

namespace olivetools {

AccountDialog::AccountDialog(UserService *userService, AuthService *authService, BiliApiClient *apiClient, QWidget *parent)
    : QDialog(parent), userService_(userService), authService_(authService), apiClient_(apiClient)
{
    setWindowTitle(QStringLiteral("B站账号管理"));
    setModal(true);
    resize(380, 320);

    auto *layout = new QVBoxLayout(this);
    listWidget_ = new QListWidget(this);
    listWidget_->setIconSize(QSize(32, 32));
    listWidget_->setSpacing(4);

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
    const qreal dpr = devicePixelRatioF();
    const QIcon placeholderIcon(ui::makeCircularAvatar(QPixmap(), 32, dpr));

    for (const auto &acc : accounts) {
        QString label = QStringLiteral("%1\nUID: %2 · 房间: %3").arg(acc.uname, acc.uid, acc.roomId);
        if (acc.uid == curUid) {
            label = QStringLiteral("★ [当前] ") + label;
        }
        auto *item = new QListWidgetItem(placeholderIcon, label, listWidget_);
        item->setData(Qt::UserRole, acc.uid);
        if (acc.uid == curUid) {
            listWidget_->setCurrentItem(item);
        }

        if (apiClient_ && !acc.face.isEmpty()) {
            const QString uid = acc.uid;
            QPointer<AccountDialog> self(this);
            apiClient_->downloadBytes(acc.face, [self, uid, dpr](bool ok, const QByteArray &bytes, const QString &) {
                if (!self || !ok) return;
                QPixmap pm;
                if (!pm.loadFromData(bytes)) return;
                const QIcon icon(ui::makeCircularAvatar(pm, 32, dpr));
                for (int i = 0; i < self->listWidget_->count(); ++i) {
                    auto *it = self->listWidget_->item(i);
                    if (it && it->data(Qt::UserRole).toString() == uid) {
                        it->setIcon(icon);
                        break;
                    }
                }
            });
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
