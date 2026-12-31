#include "ui/qr_login_dialog.hpp"

#include <QVBoxLayout>

#include "core/auth_service.hpp"
#include "ui/qr_code_renderer.hpp"

namespace olivetools {

QrLoginDialog::QrLoginDialog(AuthService *authService, QWidget *parent)
    : QDialog(parent), authService_(authService), pollTimer_(new QTimer(this))
{
    setWindowTitle(QStringLiteral("B站扫码登录"));
    setModal(true);
    setFixedSize(300, 360);

    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(20, 20, 20, 20);
    layout->setSpacing(12);
    layout->setAlignment(Qt::AlignCenter);

    qrLabel_ = new QLabel(QStringLiteral("正在生成二维码..."), this);
    qrLabel_->setFixedSize(220, 220);
    qrLabel_->setAlignment(Qt::AlignCenter);
    qrLabel_->setStyleSheet("background: #ffffff; color: #333333; border-radius: 8px; padding: 6px;");

    statusLabel_ = new QLabel(QStringLiteral("请使用 Bilibili App 扫码登录"), this);
    statusLabel_->setAlignment(Qt::AlignCenter);
    statusLabel_->setWordWrap(true);

    refreshBtn_ = new QPushButton(QStringLiteral("刷新二维码"), this);
    connect(refreshBtn_, &QPushButton::clicked, this, &QrLoginDialog::requestNewQrcode);

    layout->addWidget(qrLabel_, 0, Qt::AlignCenter);
    layout->addWidget(statusLabel_);
    layout->addWidget(refreshBtn_);

    pollTimer_->setInterval(2000);
    connect(pollTimer_, &QTimer::timeout, this, &QrLoginDialog::pollOnce);

    requestNewQrcode();
}

QrLoginDialog::~QrLoginDialog()
{
    if (pollTimer_) {
        pollTimer_->stop();
    }
}

void QrLoginDialog::requestNewQrcode()
{
    pollTimer_->stop();
    pollingInFlight_ = false;
    qrcodeKey_.clear();
    refreshBtn_->setEnabled(false);
    qrLabel_->setPixmap(QPixmap());
    qrLabel_->setText(QStringLiteral("正在生成二维码..."));
    statusLabel_->setText(QStringLiteral("正在请求登录二维码..."));

    authService_->generateQrcode([this](bool ok, const QString &qrUrl, const QString &key, const QString &err) {
        refreshBtn_->setEnabled(true);
        if (!ok) {
            qrLabel_->setText(QStringLiteral("生成失败"));
            statusLabel_->setText(err);
            return;
        }
        qrcodeKey_ = key;
        const QPixmap pm = QrCodeRenderer::render(qrUrl, 208);
        if (pm.isNull()) {
            qrLabel_->setText(QStringLiteral("二维码渲染失败"));
            return;
        }
        qrLabel_->setPixmap(pm);
        statusLabel_->setText(QStringLiteral("请使用 Bilibili App 扫码登录"));
        pollTimer_->start();
    });
}

void QrLoginDialog::pollOnce()
{
    if (qrcodeKey_.isEmpty() || pollingInFlight_) {
        return;
    }
    pollingInFlight_ = true;
    authService_->pollQrcode(qrcodeKey_, [this](QrLoginStatus status, const QString &msg, const AccountInfo &acc) {
        pollingInFlight_ = false;
        statusLabel_->setText(msg);

        switch (status) {
        case QrLoginStatus::WaitingScan:
        case QrLoginStatus::ScannedWaiting:
            break;
        case QrLoginStatus::Expired:
            pollTimer_->stop();
            break;
        case QrLoginStatus::Success:
            pollTimer_->stop();
            loggedInAccount_ = acc;
            accept();
            break;
        case QrLoginStatus::Error:
            pollTimer_->stop();
            break;
        }
    });
}

} // namespace olivetools
