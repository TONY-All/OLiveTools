#include "ui/cover_crop_widget.hpp"

#include <QBuffer>
#include <QMouseEvent>
#include <QPainter>
#include <QPen>
#include <QWheelEvent>
#include <QtMath>

namespace olivetools {

CoverCropWidget::CoverCropWidget(QWidget *parent)
    : QWidget(parent)
{
    setFixedSize(320, 240); // 标准 4:3 画布
    setCursor(Qt::OpenHandCursor);
}

bool CoverCropWidget::setImage(const QImage &image)
{
    if (image.isNull() || image.width() <= 0 || image.height() <= 0) {
        return false;
    }
    sourceImage_ = image.convertToFormat(QImage::Format_RGB32);
    zoom_ = 1.0;
    offset_ = QPointF(0.0, 0.0);
    clampOffset();
    emit zoomPercentChanged(100);
    update();
    return true;
}

void CoverCropWidget::setZoomPercent(int percent)
{
    const qreal clamped = qBound(100, percent, 400) / 100.0;
    if (qFuzzyCompare(clamped, zoom_)) {
        return;
    }
    const qreal ratio = clamped / zoom_;
    zoom_ = clamped;
    offset_ *= ratio;
    clampOffset();
    update();
}

qreal CoverCropWidget::baseScale() const
{
    if (sourceImage_.isNull()) return 1.0;
    const qreal sx = static_cast<qreal>(width()) / static_cast<qreal>(sourceImage_.width());
    const qreal sy = static_cast<qreal>(height()) / static_cast<qreal>(sourceImage_.height());
    return qMax(sx, sy);
}

void CoverCropWidget::clampOffset()
{
    if (sourceImage_.isNull()) {
        offset_ = QPointF(0.0, 0.0);
        return;
    }
    const qreal scale = baseScale() * zoom_;
    const qreal drawnW = sourceImage_.width() * scale;
    const qreal drawnH = sourceImage_.height() * scale;
    const qreal maxDx = qMax(0.0, (drawnW - width()) / 2.0);
    const qreal maxDy = qMax(0.0, (drawnH - height()) / 2.0);
    offset_.setX(qBound(-maxDx, offset_.x(), maxDx));
    offset_.setY(qBound(-maxDy, offset_.y(), maxDy));
}

void CoverCropWidget::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing, true);
    p.setRenderHint(QPainter::SmoothPixmapTransform, true);

    p.fillRect(rect(), QColor(24, 26, 32));

    if (sourceImage_.isNull()) {
        p.setPen(QColor(150, 156, 166));
        p.drawText(rect(), Qt::AlignCenter, QStringLiteral("请点击右侧「选择本地图片」\n支持 JPG / PNG / WebP（4:3 裁剪）"));
    } else {
        const qreal scale = baseScale() * zoom_;
        const qreal drawnW = sourceImage_.width() * scale;
        const qreal drawnH = sourceImage_.height() * scale;
        const qreal left = (width() - drawnW) / 2.0 + offset_.x();
        const qreal top = (height() - drawnH) / 2.0 + offset_.y();
        p.drawImage(QRectF(left, top, drawnW, drawnH), sourceImage_);

        // 核心安全区虚线参考框（内缩 10%）
        QPen safePen(QColor(255, 255, 255, 110), 1.0, Qt::DashLine);
        p.setPen(safePen);
        p.setBrush(Qt::NoBrush);
        p.drawRect(rect().adjusted(width() / 10, height() / 10, -width() / 10, -height() / 10));
    }

    // 外框
    p.setPen(QPen(QColor(255, 255, 255, 170), 1.5));
    p.setBrush(Qt::NoBrush);
    p.drawRect(rect().adjusted(1, 1, -1, -1));
}

void CoverCropWidget::mousePressEvent(QMouseEvent *event)
{
    if (event->button() == Qt::LeftButton && !sourceImage_.isNull()) {
        dragging_ = true;
        lastMousePos_ = event->pos();
        setCursor(Qt::ClosedHandCursor);
    }
    QWidget::mousePressEvent(event);
}

void CoverCropWidget::mouseMoveEvent(QMouseEvent *event)
{
    if (dragging_ && !sourceImage_.isNull()) {
        const QPoint delta = event->pos() - lastMousePos_;
        lastMousePos_ = event->pos();
        offset_ += QPointF(delta.x(), delta.y());
        clampOffset();
        update();
    }
    QWidget::mouseMoveEvent(event);
}

void CoverCropWidget::mouseReleaseEvent(QMouseEvent *event)
{
    if (event->button() == Qt::LeftButton && dragging_) {
        dragging_ = false;
        setCursor(Qt::OpenHandCursor);
    }
    QWidget::mouseReleaseEvent(event);
}

void CoverCropWidget::wheelEvent(QWheelEvent *event)
{
    if (sourceImage_.isNull()) {
        QWidget::wheelEvent(event);
        return;
    }
    const int step = event->angleDelta().y() > 0 ? 15 : -15;
    const int nextPercent = qBound(100, zoomPercent() + step, 400);
    setZoomPercent(nextPercent);
    emit zoomPercentChanged(nextPercent);
    event->accept();
}

QByteArray CoverCropWidget::renderCroppedJpeg(int outWidth, int outHeight, int quality) const
{
    if (sourceImage_.isNull() || outWidth <= 0 || outHeight <= 0) {
        return QByteArray();
    }

    const qreal scale = baseScale() * zoom_;
    const qreal drawnW = sourceImage_.width() * scale;
    const qreal drawnH = sourceImage_.height() * scale;
    const qreal left = (width() - drawnW) / 2.0 + offset_.x();
    const qreal top = (height() - drawnH) / 2.0 + offset_.y();

    const qreal srcX = (0.0 - left) / scale;
    const qreal srcY = (0.0 - top) / scale;
    const qreal srcW = static_cast<qreal>(width()) / scale;
    const qreal srcH = static_cast<qreal>(height()) / scale;
    const QRectF srcRect(srcX, srcY, srcW, srcH);

    QImage out(outWidth, outHeight, QImage::Format_RGB32);
    out.fill(Qt::black);
    {
        QPainter p(&out);
        p.setRenderHint(QPainter::Antialiasing, true);
        p.setRenderHint(QPainter::SmoothPixmapTransform, true);
        p.drawImage(QRectF(0, 0, outWidth, outHeight), sourceImage_, srcRect);
    }

    QByteArray bytes;
    QBuffer buffer(&bytes);
    buffer.open(QIODevice::WriteOnly);
    out.save(&buffer, "JPEG", quality);
    return bytes;
}

} // namespace olivetools
