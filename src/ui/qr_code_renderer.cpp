#include "ui/qr_code_renderer.hpp"

#include <QImage>
#include <QRgb>

#include "qrcodegen.hpp"

namespace olivetools {

QPixmap QrCodeRenderer::render(const QString &text, int targetSizePx, int quietZoneModules)
{
    if (text.isEmpty() || targetSizePx <= 0) {
        return QPixmap();
    }

    const QByteArray utf8 = text.toUtf8();
    const qrcodegen::QrCode qr = qrcodegen::QrCode::encodeText(utf8.constData(), qrcodegen::QrCode::Ecc::MEDIUM);
    const int size = qr.getSize();
    const int totalModules = size + quietZoneModules * 2;

    QImage img(totalModules, totalModules, QImage::Format_RGB32);
    img.fill(Qt::white);

    const QRgb black = qRgb(0, 0, 0);
    for (int y = 0; y < size; ++y) {
        for (int x = 0; x < size; ++x) {
            if (qr.getModule(x, y)) {
                img.setPixel(x + quietZoneModules, y + quietZoneModules, black);
            }
        }
    }

    const QImage scaled = img.scaled(targetSizePx, targetSizePx, Qt::KeepAspectRatio, Qt::FastTransformation);
    return QPixmap::fromImage(scaled);
}

} // namespace olivetools
