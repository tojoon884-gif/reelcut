#include "Segments.h"

#include <QString>

#include <algorithm>
#include <cmath>

namespace seg {

static constexpr double kMinLength = 1e-3; // drop slivers shorter than 1 ms

static bool sameSpeed(const Segment &x, const Segment &y)
{
    return std::fabs(x.speed - y.speed) < 1e-4;
}

// Sort, drop slivers, join touching parts of the same speed. Where parts of different speeds
// overlap, the earlier part wins and the later one starts where it ends.
static Segments normalized(Segments s)
{
    std::sort(s.begin(), s.end(), [](const Segment &x, const Segment &y) { return x.start < y.start; });
    Segments out;
    for (Segment p : s) {
        if (!out.isEmpty() && p.start < out.last().end && !sameSpeed(p, out.last()))
            p.start = out.last().end;
        if (p.length() < kMinLength)
            continue;
        if (!out.isEmpty() && sameSpeed(p, out.last()) && p.start <= out.last().end + kMinLength)
            out.last().end = std::max(out.last().end, p.end);
        else
            out.append(p);
    }
    return out;
}

Segments removeRange(const Segments &keep, double a, double b)
{
    if (b < a)
        std::swap(a, b);
    Segments out;
    for (const Segment &p : keep) {
        if (p.end <= a || p.start >= b) {
            out.append(p);
            continue;
        }
        if (p.start < a)
            out.append({p.start, a, p.speed});
        if (p.end > b)
            out.append({b, p.end, p.speed});
    }
    return normalized(out);
}

Segments keepOnly(const Segments &keep, double a, double b)
{
    if (b < a)
        std::swap(a, b);
    Segments out;
    for (const Segment &p : keep) {
        const double s = std::max(p.start, a);
        const double e = std::min(p.end, b);
        if (e > s)
            out.append({s, e, p.speed});
    }
    return normalized(out);
}

Segments setSpeed(const Segments &keep, double a, double b, double speed)
{
    if (b < a)
        std::swap(a, b);
    Segments out;
    for (const Segment &p : keep) {
        if (p.end <= a || p.start >= b) {
            out.append(p);
            continue;
        }
        if (p.start < a)
            out.append({p.start, a, p.speed});
        out.append({std::max(p.start, a), std::min(p.end, b), speed});
        if (p.end > b)
            out.append({b, p.end, p.speed});
    }
    return normalized(out);
}

double total(const Segments &keep)
{
    double t = 0;
    for (const Segment &p : keep)
        t += p.length();
    return t;
}

double outputTotal(const Segments &keep)
{
    double t = 0;
    for (const Segment &p : keep)
        t += p.outputLength();
    return t;
}

bool hasSpeedChange(const Segments &keep)
{
    for (const Segment &p : keep)
        if (!p.normalSpeed())
            return true;
    return false;
}

bool contains(const Segments &keep, double t)
{
    for (const Segment &p : keep)
        if (t >= p.start && t < p.end)
            return true;
    return false;
}

double speedAt(const Segments &keep, double t)
{
    for (const Segment &p : keep)
        if (t >= p.start && t < p.end)
            return p.speed;
    return 1.0;
}

double nextKeptStart(const Segments &keep, double t)
{
    for (const Segment &p : keep)
        if (p.start > t)
            return p.start;
    return -1;
}

bool onKeyframe(const QVector<double> &kf, double t, double tol)
{
    auto it = std::lower_bound(kf.begin(), kf.end(), t - tol);
    return it != kf.end() && std::fabs(*it - t) <= tol;
}

Segments snapToKeyframes(const Segments &keep, const QVector<double> &kf, double duration, double tol)
{
    if (kf.isEmpty())
        return keep;
    Segments out;
    for (int i = 0; i < keep.size(); ++i) {
        const Segment &p = keep[i];
        Segment q = p;
        if (p.normalSpeed()) {
            // Start: last keyframe at or before start (allowing tol), else the very beginning.
            auto it = std::upper_bound(kf.begin(), kf.end(), p.start + tol);
            q.start = (it == kf.begin()) ? 0.0 : *(it - 1);
            if (q.start <= tol)
                q.start = 0.0;
            // End: first keyframe at or after end (allowing tol), else the end of the file.
            auto jt = std::lower_bound(kf.begin(), kf.end(), p.end - tol);
            q.end = (jt == kf.end() || duration - p.end <= tol) ? duration : *jt;
            // Never grow into a neighbour that plays at another speed.
            if (i > 0 && !keep[i - 1].normalSpeed())
                q.start = std::max(q.start, keep[i - 1].end);
            if (i + 1 < keep.size() && !keep[i + 1].normalSpeed())
                q.end = std::min(q.end, keep[i + 1].start);
        }
        out.append(q);
    }
    return normalized(out);
}

QString speedLabel(double speed)
{
    return QString::number(speed, 'g', 3) + QChar(0x00D7);
}

} // namespace seg
