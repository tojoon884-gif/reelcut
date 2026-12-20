#include "ExportPlan.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSet>
#include <QTextStream>

#include <algorithm>
#include <cmath>

static QString num(double v)
{
    return QString::number(v, 'f', 6);
}

static double tolFor(const MediaInfo &m)
{
    return m.frameDuration() * 0.5;
}

static const QSet<QString> kMp4Video = {"h264", "hevc", "av1", "mpeg4", "vp9"};
static const QSet<QString> kMp4Audio = {"aac", "mp3", "opus", "ac3", "eac3", "alac", "flac"};

LosslessCheck checkLossless(const QVector<PlanItem> &items)
{
    if (items.isEmpty())
        return {false, QStringLiteral("nothing to export")};
    for (const PlanItem &it : items)
        if (!it.seg.normalSpeed())
            return {false, QStringLiteral("a section of %1 plays at %2 (speed changes are re-encoded)")
                               .arg(QFileInfo(it.info.path).fileName(), seg::speedLabel(it.seg.speed))};
    const MediaInfo &first = items.first().info;
    if (!kMp4Video.contains(first.vCodec))
        return {false, QStringLiteral("%1 video can't be copied into MP4").arg(first.vCodec)};
    if (first.hasAudio && !kMp4Audio.contains(first.aCodec))
        return {false, QStringLiteral("%1 audio can't be copied into MP4").arg(first.aCodec)};

    const QString sig = first.streamSignature();
    for (const PlanItem &it : items) {
        if (it.info.streamSignature() != sig)
            return {false, QStringLiteral("%1 has a different format from %2 (%3 vs %4)")
                               .arg(QFileInfo(it.info.path).fileName(), QFileInfo(first.path).fileName(),
                                    it.info.summary(), first.summary())};
    }
    for (const PlanItem &it : items) {
        const MediaInfo &m = it.info;
        const QString name = QFileInfo(m.path).fileName();
        if (!m.keyframesReady)
            return {false, QStringLiteral("still reading keyframes of %1").arg(name)};
        const double tol = tolFor(m);
        if (it.seg.start > tol && !seg::onKeyframe(m.keyframes, it.seg.start, tol))
            return {false, QStringLiteral("a cut in %1 at %2 is not on a keyframe")
                               .arg(name, media::formatTime(it.seg.start))};
        if (m.duration - it.seg.end > tol && !seg::onKeyframe(m.keyframes, it.seg.end, tol))
            return {false, QStringLiteral("a cut in %1 at %2 is not on a keyframe")
                               .arg(name, media::formatTime(it.seg.end))};
    }
    return {true, QStringLiteral("all cuts are on keyframes and all clips share one format")};
}

static QStringList commonHead()
{
    return {"-hide_banner", "-nostdin", "-y", "-v", "warning", "-progress", "pipe:1", "-nostats"};
}

// Concat-demuxer list entry: forward slashes, single quotes escaped as '\''.
static QString concatLine(const QString &path)
{
    QString p = QDir::fromNativeSeparators(path);
    p.replace("'", "'\\''");
    return QStringLiteral("file '%1'\n").arg(p);
}

static ExportPlan buildLossless(const QVector<PlanItem> &items, const QString &outPath, const QString &tempDir)
{
    ExportPlan plan;
    plan.lossless = true;

    // Split each source file once, at every keyframe that starts or ends a kept part. The segment
    // muxer starts a new piece at the first keyframe at or after each given time, so give times a
    // hair before the keyframe.
    struct Source {
        QString path;
        QVector<double> cuts; // sorted keyframe times
        QString pattern;
    };
    QVector<Source> sources;
    auto sourceIndex = [&](const QString &path) {
        for (int i = 0; i < sources.size(); ++i)
            if (sources[i].path == path)
                return i;
        sources.append({path, {}, {}});
        return int(sources.size() - 1);
    };
    for (const PlanItem &it : items) {
        Source &s = sources[sourceIndex(it.info.path)];
        const double tol = tolFor(it.info);
        for (double t : {it.seg.start, it.seg.end}) {
            if (t <= tol || it.info.duration - t <= tol)
                continue;
            // Use the exact keyframe time the cut is on.
            auto k = std::lower_bound(it.info.keyframes.begin(), it.info.keyframes.end(), t - tol);
            const double kt = (k != it.info.keyframes.end()) ? *k : t;
            bool dup = false;
            for (double c : s.cuts)
                dup = dup || std::fabs(c - kt) < 1e-6;
            if (!dup)
                s.cuts.append(kt);
        }
    }

    const PlanItem *anyItem = &items.first();
    for (int i = 0; i < sources.size(); ++i) {
        Source &s = sources[i];
        std::sort(s.cuts.begin(), s.cuts.end());
        s.pattern = QDir(tempDir).filePath(QStringLiteral("src") + QString::number(i) + QStringLiteral("_%03d.mp4"));
        QStringList times;
        for (double c : s.cuts)
            times << num(std::max(0.0, c - 0.0005));
        QStringList a = commonHead();
        a << "-i" << s.path << "-map" << "0:v:0" << "-map" << "0:a:0?" << "-c" << "copy";
        a << "-f" << "segment";
        if (!times.isEmpty())
            a << "-segment_times" << times.join(',');
        a << "-reset_timestamps" << "1" << "-segment_format" << "mp4" << QDir::toNativeSeparators(s.pattern);
        double dur = 0;
        for (const PlanItem &it : items)
            if (it.info.path == s.path)
                dur = it.info.duration;
        plan.jobs.append({QStringLiteral("Splitting %1 at keyframes (copy)").arg(QFileInfo(s.path).fileName()), a, dur});
    }

    // List the pieces each kept part is made of, in order.
    const QString listPath = QDir(tempDir).filePath("concat.txt");
    QFile f(listPath);
    if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        plan.error = QStringLiteral("Could not write %1").arg(listPath);
        return plan;
    }
    QTextStream ts(&f);
    ts << "ffconcat version 1.0\n";
    for (const PlanItem &it : items) {
        const int si = sourceIndex(it.info.path);
        const Source &s = sources[si];
        const double tol = tolFor(it.info);
        int first = 0, last = 0;
        for (double c : s.cuts) {
            if (c <= it.seg.start + tol)
                ++first;
            if (c < it.seg.end - tol)
                ++last;
        }
        for (int p = first; p <= last; ++p)
            ts << concatLine(QString(s.pattern).replace("%03d", QStringLiteral("%1").arg(p, 3, 10, QChar('0'))));
        plan.outputDuration += it.seg.length();
    }
    f.close();

    QStringList a = commonHead();
    a << "-f" << "concat" << "-safe" << "0" << "-i" << QDir::toNativeSeparators(listPath);
    a << "-map" << "0" << "-c" << "copy";
    if (anyItem->info.vCodec == "hevc")
        a << "-tag:v" << "hvc1"; // so Windows and Apple players accept HEVC in MP4
    a << "-movflags" << "+faststart" << QDir::toNativeSeparators(outPath);
    plan.jobs.append({QStringLiteral("Joining %1 part(s) (copy)").arg(items.size()), a, plan.outputDuration});
    return plan;
}

static ExportPlan buildReencode(const QVector<PlanItem> &items, const QString &outPath)
{
    ExportPlan plan;
    const MediaInfo &first = items.first().info;
    const int w = (first.width / 2) * 2, h = (first.height / 2) * 2;
    const QString fps = first.fps > 0 ? first.fpsStr : QStringLiteral("30");
    bool anyAudio = false;
    for (const PlanItem &it : items)
        anyAudio = anyAudio || it.info.hasAudio;

    QStringList a = commonHead();
    QString graph, concatIn;
    int input = 0;
    for (int k = 0; k < items.size(); ++k) {
        const PlanItem &it = items[k];
        const double len = it.seg.length();          // seconds read from the source
        const double outLen = it.seg.outputLength(); // seconds in the export, after the speed change
        const double speed = it.seg.speed;
        // Seeking before -i while re-encoding is frame-exact.
        a << "-ss" << num(it.seg.start) << "-t" << num(len) << "-i" << it.info.path;
        const int vIn = input++;
        graph += QStringLiteral("[%1:v:0]scale=%2:%3:force_original_aspect_ratio=decrease,"
                                "pad=%2:%3:(ow-iw)/2:(oh-ih)/2,setsar=1,format=yuv420p,"
                                "trim=duration=%5,setpts=(PTS-STARTPTS)/%6,fps=%4,trim=duration=%7[v%8];")
                     .arg(vIn).arg(w).arg(h).arg(fps, num(len), num(speed), num(outLen)).arg(k);
        concatIn += QStringLiteral("[v%1]").arg(k);
        if (anyAudio) {
            QString aSrc;
            if (it.info.hasAudio) {
                aSrc = QStringLiteral("[%1:a:0]").arg(vIn);
            } else {
                a << "-f" << "lavfi" << "-t" << num(outLen) << "-i" << "anullsrc=r=48000:cl=stereo";
                aSrc = QStringLiteral("[%1:a:0]").arg(input++);
            }
            // Change the tempo (atempo takes 0.5..2 per step, so chain steps), then pad or trim
            // the audio to the exact length of the video part, so parts stay in sync.
            QString tempo;
            if (it.info.hasAudio) {
                double s = speed;
                while (s > 2.0 + 1e-9) { tempo += "atempo=2,"; s /= 2.0; }
                while (s < 0.5 - 1e-9) { tempo += "atempo=0.5,"; s /= 0.5; }
                if (std::fabs(s - 1.0) > 1e-6)
                    tempo += QStringLiteral("atempo=%1,").arg(num(s));
            }
            graph += QStringLiteral("%1aformat=sample_fmts=fltp:sample_rates=48000:channel_layouts=stereo,"
                                    "asetpts=PTS-STARTPTS,%2apad=whole_dur=%3,atrim=duration=%3[a%4];")
                         .arg(aSrc, tempo, num(outLen))
                         .arg(k);
            concatIn += QStringLiteral("[a%1]").arg(k);
        }
        plan.outputDuration += outLen;
    }
    graph += concatIn + QStringLiteral("concat=n=%1:v=1:a=%2[vout]").arg(items.size()).arg(anyAudio ? 1 : 0);
    if (anyAudio)
        graph += "[aout]";
    a << "-filter_complex" << graph << "-map" << "[vout]";
    if (anyAudio)
        a << "-map" << "[aout]" << "-c:a" << "aac" << "-b:a" << "192k";
    a << "-c:v" << "libx264" << "-preset" << "medium" << "-crf" << "18" << "-pix_fmt" << "yuv420p";
    a << "-movflags" << "+faststart" << QDir::toNativeSeparators(outPath);
    plan.jobs.append({QStringLiteral("Re-encoding %1 part(s) to H.264/AAC").arg(items.size()), a, plan.outputDuration});
    return plan;
}

ExportPlan buildPlan(const QVector<PlanItem> &items, ExportMode mode, const QString &outPath, const QString &tempDir)
{
    if (items.isEmpty()) {
        ExportPlan p;
        p.error = QStringLiteral("Nothing to export: every part has been cut out.");
        return p;
    }
    for (const PlanItem &it : items) {
        if (QFileInfo(it.info.path).canonicalFilePath() == QFileInfo(outPath).canonicalFilePath()
            && QFileInfo::exists(outPath)) {
            ExportPlan p;
            p.error = QStringLiteral("The output file is one of the inputs. Choose another name.");
            return p;
        }
    }
    if (mode == ExportMode::Reencode) {
        ExportPlan p = buildReencode(items, outPath);
        p.why = QStringLiteral("re-encode was chosen");
        return p;
    }
    const LosslessCheck c = checkLossless(items);
    ExportPlan p = c.ok ? buildLossless(items, outPath, tempDir) : buildReencode(items, outPath);
    p.why = c.reason;
    return p;
}

ExportPlan buildConvertPlan(const MediaInfo &info, const QString &outPath)
{
    ExportPlan plan;
    if (!info.hasVideo || info.width < 2 || info.height < 2) {
        plan.error = info.error.isEmpty() ? QStringLiteral("The file has no video stream.") : info.error;
        return plan;
    }
    if (QFileInfo::exists(outPath)
        && QFileInfo(info.path).canonicalFilePath() == QFileInfo(outPath).canonicalFilePath()) {
        plan.error = QStringLiteral("The output file is the input file. Choose another name.");
        return plan;
    }
    plan.why = QStringLiteral("converting to H.264/AAC");
    plan.outputDuration = info.duration;

    // Use a constant rate high enough to keep every frame. Browser recordings have uneven frame times
    // and may claim 1000 fps; 60 is enough for those.
    const double base = media::parseRate(info.baseRateStr);
    const QString fps = (base >= 1 && base <= 240) ? info.baseRateStr : QStringLiteral("60");
    // H.264 4:2:0 needs an even size. The size is fixed because a recording can change size midway.
    const int w = (info.width / 2) * 2, h = (info.height / 2) * 2;

    QStringList a = commonHead();
    a << "-i" << info.path << "-map" << "0:v:0" << "-map" << "0:a:0?";
    a << "-vf" << QStringLiteral("scale=%1:%2:force_original_aspect_ratio=decrease,"
                                 "pad=%1:%2:(ow-iw)/2:(oh-ih)/2,setsar=1,fps=%3,format=yuv420p")
                      .arg(w).arg(h).arg(fps);
    a << "-c:v" << "libx264" << "-preset" << "medium" << "-crf" << "18";
    if (info.hasAudio)
        a << "-c:a" << "aac" << "-b:a" << "192k";
    a << "-movflags" << "+faststart" << QDir::toNativeSeparators(outPath);
    plan.jobs.append({QStringLiteral("Converting %1 to MP4").arg(QFileInfo(info.path).fileName()), a, info.duration});
    return plan;
}

QString convertOutputPath(const QString &source)
{
    const QFileInfo fi(source);
    const QDir dir = fi.absoluteDir();
    QString path = dir.filePath(fi.completeBaseName() + ".mp4");
    for (int n = 2; QFileInfo::exists(path); ++n)
        path = dir.filePath(fi.completeBaseName() + QStringLiteral("_%1.mp4").arg(n));
    return path;
}
