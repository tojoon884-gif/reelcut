#pragma once
#include <QString>
#include <QVector>

// What ffprobe says about one input file.
struct MediaInfo {
    QString path;
    bool ok = false;
    QString error;

    double duration = 0; // seconds
    bool hasVideo = false;
    bool hasAudio = false;

    QString vCodec, vProfile, pixFmt, fpsStr; // fpsStr like "30/1" or "30000/1001"
    int width = 0, height = 0;
    double fps = 0;
    QString baseRateStr; // ffprobe's r_frame_rate: the lowest rate that can show every frame

    QString aCodec;
    int sampleRate = 0, channels = 0;

    QVector<double> keyframes; // video keyframe times in seconds, sorted
    bool keyframesReady = false;

    double frameDuration() const { return fps > 0 ? 1.0 / fps : 1.0 / 30.0; }
    // Everything that has to match for two files to be joined without re-encoding.
    QString streamSignature() const;
    // One line for the UI, e.g. "h264 1920x1080 30 fps, aac 48 kHz stereo".
    QString summary() const;
};

namespace media {

// Find ffmpeg / ffprobe next to the program or on the PATH. Empty if not found.
QString findTool(const QString &name);

// Run ffprobe on a file and fill in everything except the keyframes. Blocks for a moment.
MediaInfo probe(const QString &ffprobe, const QString &path);

// Arguments for ffprobe that list the video packets; parseKeyframes() reads its output.
QStringList keyframeProbeArgs(const QString &path);
QVector<double> parseKeyframes(const QByteArray &csv);

// Blocking helper: probe() plus the keyframe list.
MediaInfo probeWithKeyframes(const QString &ffprobe, const QString &path);

// "30000/1001" -> 29.97. 0 if it is not a rate.
double parseRate(const QString &r);

QString formatTime(double seconds, bool withMillis = true);

} // namespace media
