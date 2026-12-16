#pragma once
#include <QString>
#include <QVector>

// A part of a clip that is kept in the export, in seconds from the start of the file, and the
// speed it is played at in the export (2 = twice as fast, 0.5 = half speed).
struct Segment {
    double start = 0;
    double end = 0;
    double speed = 1.0;
    double length() const { return end - start; }
    double outputLength() const { return (end - start) / speed; }
    bool normalSpeed() const { return speed > 0.9999 && speed < 1.0001; }
};
using Segments = QVector<Segment>;

namespace seg {

// Remove [a, b) from the kept parts ("cut out a section").
Segments removeRange(const Segments &keep, double a, double b);
// Keep only what lies inside [a, b) ("keep only this section").
Segments keepOnly(const Segments &keep, double a, double b);
// Play the kept parts inside [a, b) at `speed`. Parts outside keep their speed; cut parts stay cut.
Segments setSpeed(const Segments &keep, double a, double b, double speed);
// Source time kept, and how long that becomes in the export (after speed changes).
double total(const Segments &keep);
double outputTotal(const Segments &keep);
bool hasSpeedChange(const Segments &keep);
// Is time t inside a kept part?
bool contains(const Segments &keep, double t);
// Speed of the kept part at t, or 1 if t is not in a kept part.
double speedAt(const Segments &keep, double t);
// Start of the first kept part after t, or -1 if there is none.
double nextKeptStart(const Segments &keep, double t);

// Widen every kept part outward to keyframes, so that it can be cut without re-encoding:
// a start moves back to the keyframe at or before it, an end moves forward to the keyframe at
// or after it (or to the end of the file). Parts that then touch are joined. `tol` is how close
// (in seconds) a time must be to a keyframe to count as on it. Parts with a speed change are
// left alone (they are re-encoded anyway), and normal parts never grow into them.
Segments snapToKeyframes(const Segments &keep, const QVector<double> &keyframes,
                         double duration, double tol);

// Is t within tol of a keyframe? keyframes must be sorted.
bool onKeyframe(const QVector<double> &keyframes, double t, double tol);

// "2×", "0.5×", "1.25×"
QString speedLabel(double speed);

} // namespace seg
