#pragma once

#include <QDialog>
#include <QString>

namespace olivetools {

class FaceVerifyDialog : public QDialog {
    Q_OBJECT

public:
    explicit FaceVerifyDialog(const QString &qrUrl, QWidget *parent = nullptr);
};

} // namespace olivetools
