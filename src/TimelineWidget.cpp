#include "TimelineWidget.h"

#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>

#include <algorithm>

TimelineWidget::TimelineWidget(QWidget *parent) : QWidget(parent)
{
    setMouseTracking(false);
    setCursor(Qt::PointingHandCursor);
    setToolTip(tr("Green: kept. Orange / blue: kept, played faster / slower. Red: cut out. Ticks: keyframes (lossless cuts are possible there).\n"
                  "Yellow: In–Out selection. Click or drag to seek."));
}

void TimelineWidget::setDuration(double s) { m_duration = s; update(); }
void TimelineWidget::setPosition(double s) { m_pos = s; update(); }
void TimelineWidget::setKeep(const Segments &k) { m_keep = k; update(); }
void TimelineWidget::setKeyframes(const QVector<double> &kf) { m_kf = kf; update(); }
void TimelineWidget::setInOut(double in, double out) { m_in = in; m_out = out; update(); }

QRectF TimelineWidget::barRect() const
{
    return QRectF(8, 14, width() - 16, height() - 28);
}

double TimelineWidget::timeToX(double t) const
{
    const QRectF r = barRect();
    return m_duration > 0 ? r.left() + r.width() * std::clamp(t / m_duration, 0.0, 1.0) : r.left();
}

double TimelineWidget::xToTime(double x) const
{
    const QRectF r = barRect();
    return m_duration > 0 ? std::clamp((x - r.left()) / r.width(), 0.0, 1.0) * m_duration : 0;
}

void TimelineWidget::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    const QRectF r = barRect();
    const QColor cutColor(150, 45, 45), keepColor(60, 150, 80);

    p.fillRect(rect(), palette().window());
    if (m_duration <= 0) { // no clip loaded
        p.fillRect(r, palette().mid());
        return;
    }
    p.fillRect(r, cutColor);
    // Kept parts: green at normal speed, orange when faster, blue when slower, with a "2×" label.
    const QColor fastColor(215, 130, 30), slowColor(55, 115, 200);
    QFont labelFont = font();
    labelFont.setPixelSize(12);
    labelFont.setBold(true);
    for (const Segment &s : m_keep) {
        const QRectF seg(QPointF(timeToX(s.start), r.top()), QPointF(timeToX(s.end), r.bottom()));
        p.fillRect(seg, s.normalSpeed() ? keepColor : s.speed > 1.0 ? fastColor : slowColor);
        if (!s.normalSpeed() && seg.width() >= 24) {
            p.setFont(labelFont);
            p.setPen(Qt::white);
            p.drawText(seg, Qt::AlignCenter, seg::speedLabel(s.speed));
        }
    }

    // Keyframe ticks along the bottom edge.
    p.setPen(QPen(QColor(230, 230, 230, 170), 1));
    for (double k : m_kf) {
        const double x = timeToX(k);
        p.drawLine(QPointF(x, r.bottom() - 6), QPointF(x, r.bottom()));
    }

    // In/Out selection.
    const QColor sel(250, 210, 60);
    if (m_in >= 0 && m_out > m_in) {
        QColor fill = sel;
        fill.setAlpha(70);
        p.fillRect(QRectF(QPointF(timeToX(m_in), r.top()), QPointF(timeToX(m_out), r.bottom())), fill);
    }
    p.setPen(QPen(sel, 2));
    auto marker = [&](double t, bool isIn) {
        const double x = timeToX(t);
        p.drawLine(QPointF(x, r.top() - 4), QPointF(x, r.bottom() + 4));
        p.drawText(QRectF(x - 20, r.bottom() + 2, 40, 12), Qt::AlignCenter, isIn ? QStringLiteral("In") : QStringLiteral("Out"));
    };
    QFont f = font();
    f.setPixelSize(10);
    p.setFont(f);
    if (m_in >= 0)
        marker(m_in, true);
    if (m_out >= 0)
        marker(m_out, false);

    // Playhead.
    const double x = timeToX(m_pos);
    p.setPen(QPen(Qt::white, 2));
    p.drawLine(QPointF(x, 2), QPointF(x, r.bottom() + 2));
    QPainterPath tri;
    tri.moveTo(x - 5, 2);
    tri.lineTo(x + 5, 2);
    tri.lineTo(x, 9);
    tri.closeSubpath();
    p.fillPath(tri, Qt::white);
}

void TimelineWidget::mousePressEvent(QMouseEvent *e)
{
    if (e->button() == Qt::LeftButton)
        emit seekRequested(xToTime(e->position().x()));
}

void TimelineWidget::mouseMoveEvent(QMouseEvent *e)
{
    if (e->buttons() & Qt::LeftButton)
        emit seekRequested(xToTime(e->position().x()));
}
