#pragma once

#include <QByteArray>
#include <QImage>
#include <QPoint>
#include <QPointF>
#include <QWidget>

namespace olivetools {

class CoverCropWidget : public QWidget {
    Q_OBJECT

public:
    explicit CoverCropWidget(QWidget *parent = nullptr);

    bool setImage(const QImage &image);
    bool hasImage() const { return !sourceImage_.isNull(); }

    int zoomPercent() const { return qRound(zoom_ * 100.0); }
    void setZoomPercent(int percent);

    QByteArray renderCroppedJpeg(int outWidth = 1200, int outHeight = 900, int quality = 90) const;

signals:
    void zoomPercentChanged(int percent);

protected:
    void paintEvent(QPaintEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;
    void wheelEvent(QWheelEvent *event) override;

private:
    qreal baseScale() const;
    void clampOffset();

    QImage sourceImage_;
    qreal zoom_ = 1.0;
    QPointF offset_{0.0, 0.0};
    bool dragging_ = false;
    QPoint lastMousePos_;
};

} // namespace olivetools
