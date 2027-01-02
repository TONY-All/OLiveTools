#pragma once

#include <QColor>
#include <QFont>
#include <QPainter>
#include <QPainterPath>
#include <QPixmap>
#include <QRect>
#include <QtMath>

namespace olivetools::ui {

inline QPixmap makeCircularAvatar(const QPixmap &src, int logicalSize, qreal devicePixelRatio = 2.0)
{
    const qreal dpr = qMax(devicePixelRatio, 2.0);
    const int pixelSize = qRound(logicalSize * dpr);

    QPixmap out(pixelSize, pixelSize);
    out.setDevicePixelRatio(dpr);
    out.fill(Qt::transparent);

    QPainter painter(&out);
    painter.setRenderHint(QPainter::Antialiasing, true);
    painter.setRenderHint(QPainter::SmoothPixmapTransform, true);

    QPainterPath path;
    path.addEllipse(0, 0, logicalSize, logicalSize);
    painter.setClipPath(path);

    if (!src.isNull()) {
        const QPixmap scaled = src.scaled(pixelSize, pixelSize, Qt::KeepAspectRatioByExpanding, Qt::SmoothTransformation);
        const qreal drawW = scaled.width() / dpr;
        const qreal drawH = scaled.height() / dpr;
        const qreal x = (logicalSize - drawW) / 2.0;
        const qreal y = (logicalSize - drawH) / 2.0;
        painter.drawPixmap(QRectF(x, y, drawW, drawH), scaled, QRectF(0, 0, scaled.width(), scaled.height()));
    } else {
        painter.fillRect(0, 0, logicalSize, logicalSize, QColor(80, 84, 92));
        painter.setPen(QColor(210, 214, 220));
        QFont f = painter.font();
        f.setBold(true);
        f.setPixelSize(qMax(12, logicalSize / 2));
        painter.setFont(f);
        painter.drawText(QRect(0, 0, logicalSize, logicalSize), Qt::AlignCenter, QStringLiteral("B"));
    }
    return out;
}

inline QPixmap makeRoundedCover(const QPixmap &src, int logicalW, int logicalH, int radius = 4, qreal devicePixelRatio = 2.0)
{
    const qreal dpr = qMax(devicePixelRatio, 2.0);
    const int pixelW = qRound(logicalW * dpr);
    const int pixelH = qRound(logicalH * dpr);

    QPixmap out(pixelW, pixelH);
    out.setDevicePixelRatio(dpr);
    out.fill(Qt::transparent);

    QPainter painter(&out);
    painter.setRenderHint(QPainter::Antialiasing, true);
    painter.setRenderHint(QPainter::SmoothPixmapTransform, true);

    QPainterPath path;
    path.addRoundedRect(QRectF(0, 0, logicalW, logicalH), radius, radius);
    painter.setClipPath(path);

    if (!src.isNull()) {
        const QPixmap scaled = src.scaled(pixelW, pixelH, Qt::KeepAspectRatioByExpanding, Qt::SmoothTransformation);
        const qreal drawW = scaled.width() / dpr;
        const qreal drawH = scaled.height() / dpr;
        const qreal x = (logicalW - drawW) / 2.0;
        const qreal y = (logicalH - drawH) / 2.0;
        painter.drawPixmap(QRectF(x, y, drawW, drawH), scaled, QRectF(0, 0, scaled.width(), scaled.height()));
    } else {
        painter.fillRect(0, 0, logicalW, logicalH, QColor(45, 49, 58));
        painter.setPen(QColor(150, 156, 166));
        QFont f = painter.font();
        f.setPixelSize(11);
        painter.setFont(f);
        painter.drawText(QRect(0, 0, logicalW, logicalH), Qt::AlignCenter, QStringLiteral("4:3 封面"));
    }
    return out;
}

} // namespace olivetools::ui
