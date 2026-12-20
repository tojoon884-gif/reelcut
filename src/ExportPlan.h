#pragma once
#include "MediaInfo.h"
#include "Segments.h"

#include <QStringList>
#include <QVector>

// One kept part of one clip, in output order.
struct PlanItem {
    MediaInfo info;
    Segment seg;
};

enum class ExportMode {
    Auto,     // stream copy when the cuts and formats allow it, otherwise re-encode
    Reencode, // always re-encode (frame-exact cuts, any mix of formats)
};

// One ffmpeg run.
struct Job {
    QString label;
    QStringList args;
    double duration = 0; // seconds of media this job writes, for progress
};

struct LosslessCheck {
    bool ok = false;
    QString reason; // why not, or a short note why it is fine
};

struct ExportPlan {
    bool lossless = false;
    QString why;
    QVector<Job> jobs;
    double outputDuration = 0;
    QString error; // non-empty: nothing to export
};

// Can these parts be joined by copying the streams, without re-encoding?
LosslessCheck checkLossless(const QVector<PlanItem> &items);

// Build the ffmpeg runs that write outPath. Temporary pieces go into tempDir, which must exist
// and outlive the export.
ExportPlan buildPlan(const QVector<PlanItem> &items, ExportMode mode, const QString &outPath,
                     const QString &tempDir);

// Convert one whole file to an H.264/AAC MP4 that plays everywhere. Always re-encodes: VP8 can't go
// into MP4, and many players don't open VP9 or Opus in one. The length may be unknown (0), as in
// WebM files recorded by a browser; then there is no progress to report.
ExportPlan buildConvertPlan(const MediaInfo &info, const QString &outPath);

// A free file name for the converted file, next to the source: a.webm -> a.mp4, a_2.mp4, ...
QString convertOutputPath(const QString &source);
