#pragma once
#include "Segments.h"

#include <QWidget>

// Seek bar for one clip: kept parts (green), cut parts (red), keyframe ticks, the In/Out
// selection and the playhead. Click or drag to seek.
class TimelineWidget : public QWidget {
    Q_OBJECT
public:
    explicit TimelineWidget(QWidget *parent = nullptr);

    void setDuration(double seconds);
    void setPosition(double seconds);
    void setKeep(const Segments &keep);
    void setKeyframes(const QVector<double> &kf);
    void setInOut(double in, double out); // -1 = not set

    QSize sizeHint() const override { return {600, 64}; }
    QSize minimumSizeHint() const override { return {200, 64}; }

signals:
    void seekRequested(double seconds);

protected:
    void paintEvent(QPaintEvent *) override;
    void mousePressEvent(QMouseEvent *) override;
    void mouseMoveEvent(QMouseEvent *) override;

private:
    double xToTime(double x) const;
    double timeToX(double t) const;
    QRectF barRect() const;

    double m_duration = 0, m_pos = 0, m_in = -1, m_out = -1;
    Segments m_keep;
    QVector<double> m_kf;
};
