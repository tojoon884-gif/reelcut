#include "MediaInfo.h"

#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QStandardPaths>

#include <algorithm>
#include <cmath>

QString MediaInfo::streamSignature() const
{
    QString s = QStringLiteral("v=%1/%2/%3x%4/%5/%6").arg(vCodec, vProfile).arg(width).arg(height).arg(pixFmt, fpsStr);
    if (hasAudio)
        s += QStringLiteral(" a=%1/%2/%3").arg(aCodec).arg(sampleRate).arg(channels);
    else
        s += QStringLiteral(" a=none");
    return s;
}

QString MediaInfo::summary() const
{
    QString s;
    if (hasVideo)
        s = QStringLiteral("%1 %2x%3 %4 fps").arg(vCodec).arg(width).arg(height).arg(fps, 0, 'g', 5);
    if (hasAudio)
        s += QStringLiteral(", %1 %2 kHz %3")
                 .arg(aCodec)
                 .arg(sampleRate / 1000.0, 0, 'g', 4)
                 .arg(channels == 1 ? QStringLiteral("mono") : channels == 2 ? QStringLiteral("stereo")
                                                                             : QStringLiteral("%1 ch").arg(channels));
    else
        s += QStringLiteral(", no audio");
    return s;
}

namespace media {

QString findTool(const QString &name)
{
    const QString local = QDir(QCoreApplication::applicationDirPath()).filePath(name + QStringLiteral(".exe"));
    if (QFileInfo::exists(local))
        return local;
    return QStandardPaths::findExecutable(name);
}

double parseRate(const QString &r)
{
    const QStringList p = r.split('/');
    if (p.size() == 2) {
        const double d = p[1].toDouble();
        return d > 0 ? p[0].toDouble() / d : 0;
    }
    return r.toDouble();
}

MediaInfo probe(const QString &ffprobe, const QString &path)
{
    MediaInfo m;
    m.path = path;
    QProcess p;
    p.start(ffprobe, {"-v", "error", "-print_format", "json", "-show_format", "-show_streams", path});
    if (!p.waitForFinished(60000) || p.exitCode() != 0) {
        m.error = QString::fromUtf8(p.readAllStandardError()).trimmed();
        if (m.error.isEmpty())
            m.error = QStringLiteral("ffprobe could not read the file.");
        return m;
    }
    const QJsonObject root = QJsonDocument::fromJson(p.readAllStandardOutput()).object();
    double streamDuration = 0;
    for (const QJsonValue &v : root.value("streams").toArray()) {
        const QJsonObject s = v.toObject();
        const QString type = s.value("codec_type").toString();
        // Cover art is stored as a one-frame video stream; skip it.
        if (s.value("disposition").toObject().value("attached_pic").toInt() == 1)
            continue;
        if (type == "video" && !m.hasVideo) {
            m.hasVideo = true;
            m.vCodec = s.value("codec_name").toString();
            m.vProfile = s.value("profile").toString();
            m.pixFmt = s.value("pix_fmt").toString();
            m.width = s.value("width").toInt();
            m.height = s.value("height").toInt();
            m.fpsStr = s.value("avg_frame_rate").toString();
            m.fps = parseRate(m.fpsStr);
            m.baseRateStr = s.value("r_frame_rate").toString();
            if (m.fps <= 0) {
                m.fpsStr = m.baseRateStr;
                m.fps = parseRate(m.fpsStr);
            }
            streamDuration = s.value("duration").toString().toDouble();
        } else if (type == "audio" && !m.hasAudio) {
            m.hasAudio = true;
            m.aCodec = s.value("codec_name").toString();
            m.sampleRate = s.value("sample_rate").toString().toInt();
            m.channels = s.value("channels").toInt();
        }
    }
    m.duration = root.value("format").toObject().value("duration").toString().toDouble();
    if (m.duration <= 0)
        m.duration = streamDuration;
    if (!m.hasVideo)
        m.error = QStringLiteral("The file has no video stream.");
    else if (m.duration <= 0)
        m.error = QStringLiteral("The file does not say how long it is (common for videos recorded in a browser). "
                                 "Convert it to MP4 first, then add the MP4.");
    else
        m.ok = true;
    return m;
}

QStringList keyframeProbeArgs(const QString &path)
{
    // Reading packet flags is fast: nothing is decoded.
    return {"-v", "error", "-select_streams", "v:0", "-show_entries", "packet=pts_time,flags", "-of", "csv=p=0", path};
}

QVector<double> parseKeyframes(const QByteArray &csv)
{
    QVector<double> kf;
    for (const QByteArray &line : csv.split('\n')) {
        const int comma = line.indexOf(',');
        if (comma <= 0 || line.indexOf('K', comma) < 0)
            continue;
        bool ok = false;
        const double t = line.left(comma).toDouble(&ok);
        if (ok)
            kf.append(t);
    }
    std::sort(kf.begin(), kf.end());
    kf.erase(std::unique(kf.begin(), kf.end()), kf.end());
    return kf;
}

MediaInfo probeWithKeyframes(const QString &ffprobe, const QString &path)
{
    MediaInfo m = probe(ffprobe, path);
    if (!m.ok)
        return m;
    QProcess p;
    p.start(ffprobe, keyframeProbeArgs(path));
    if (p.waitForFinished(-1) && p.exitCode() == 0) {
        m.keyframes = parseKeyframes(p.readAllStandardOutput());
        m.keyframesReady = true;
    }
    return m;
}

QString formatTime(double seconds, bool withMillis)
{
    if (seconds < 0)
        seconds = 0;
    const qint64 ms = qint64(std::llround(seconds * 1000.0));
    const qint64 h = ms / 3600000, m = (ms / 60000) % 60, s = (ms / 1000) % 60, f = ms % 1000;
    QString out = QStringLiteral("%1:%2:%3").arg(h, 2, 10, QChar('0')).arg(m, 2, 10, QChar('0')).arg(s, 2, 10, QChar('0'));
    if (withMillis)
        out += QStringLiteral(".%1").arg(f, 3, 10, QChar('0'));
    return out;
}

} // namespace media
