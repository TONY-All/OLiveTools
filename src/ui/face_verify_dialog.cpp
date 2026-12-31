#include "ui/face_verify_dialog.hpp"

#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QVBoxLayout>

#include "ui/qr_code_renderer.hpp"

namespace olivetools {

FaceVerifyDialog::FaceVerifyDialog(const QString &qrUrl, QWidget *parent)
    : QDialog(parent)
{
    setWindowTitle(QStringLiteral("开播人脸认证"));
    setModal(true);
    setFixedSize(310, 380);

    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(20, 20, 20, 20);
    layout->setSpacing(12);

    auto *qrLabel = new QLabel(this);
    qrLabel->setFixedSize(220, 220);
    qrLabel->setAlignment(Qt::AlignCenter);
    qrLabel->setStyleSheet("background: #ffffff; border-radius: 8px; padding: 6px;");
    const QPixmap pm = QrCodeRenderer::render(qrUrl, 208);
    if (!pm.isNull()) {
        qrLabel->setPixmap(pm);
    } else {
        qrLabel->setText(QStringLiteral("二维码生成失败"));
    }

    auto *tipLabel = new QLabel(QStringLiteral("B 站开播需要人脸认证，请使用 Bilibili App 扫描上方二维码完成认证。"), this);
    tipLabel->setAlignment(Qt::AlignCenter);
    tipLabel->setWordWrap(true);

    auto *btnRow = new QHBoxLayout();
    auto *cancelBtn = new QPushButton(QStringLiteral("取消"), this);
    auto *doneBtn = new QPushButton(QStringLiteral("已完成认证，重新开播"), this);
    doneBtn->setDefault(true);

    connect(cancelBtn, &QPushButton::clicked, this, &QDialog::reject);
    connect(doneBtn, &QPushButton::clicked, this, &QDialog::accept);

    btnRow->addWidget(cancelBtn);
    btnRow->addWidget(doneBtn);

    layout->addWidget(qrLabel, 0, Qt::AlignCenter);
    layout->addWidget(tipLabel);
    layout->addLayout(btnRow);
}

} // namespace olivetools
