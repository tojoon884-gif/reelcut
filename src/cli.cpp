// Command-line front end to the editor's export code. It runs the same probing, cut list,
// lossless/re-encode decision and ffmpeg jobs as the window does.
//
//   reelcut_cli [--reencode] [--snap] -o OUT.mp4  FILE [--cut A-B] [--keep A-B] [--speed A-B:S] ...  FILE ...
//   reelcut_cli --convert FILE.webm ...     (writes FILE.mp4 next to each file)
//
// Times are in seconds. --cut removes A-B from the file before it, --keep keeps only A-B.
// --speed plays A-B at speed S (2 = twice as fast). --snap widens every kept part to keyframes so the export can be lossless.

#include "ExportPlan.h"
#include "Exporter.h"
#include "MediaInfo.h"
#include "Segments.h"

#include <QCoreApplication>
#include <QFileInfo>
#include <QTemporaryDir>
#include <QTextStream>

#include <cstdio>

struct CliClip {
    MediaInfo info;
    Segments keep;
};

static bool parseRange(const QString &s, double &a, double &b)
{
    const QStringList p = s.split('-');
    bool ok1 = false, ok2 = false;
    if (p.size() == 2) {
        a = p[0].toDouble(&ok1);
        b = p[1].toDouble(&ok2);
    }
    return ok1 && ok2 && b > a;
}

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    QTextStream out(stdout), err(stderr);
    const QStringList args = app.arguments().mid(1);

    const QString ffmpeg = media::findTool("ffmpeg"), ffprobe = media::findTool("ffprobe");
    if (ffmpeg.isEmpty() || ffprobe.isEmpty()) {
        err << "ffmpeg and ffprobe must be on the PATH.\n";
        return 2;
    }

    Exporter ex;
    int lastPct = -1, rc = 0;
    QObject::connect(&ex, &Exporter::jobStarted, [&](const QString &l) { out << l << "\n"; out.flush(); });
    QObject::connect(&ex, &Exporter::logLine, [&](const QString &l) {
        if (!l.startsWith('>'))
            err << "  ffmpeg: " << l << "\n";
    });
    QObject::connect(&ex, &Exporter::progress, [&](double f) {
        const int pct = int(f * 100);
        if (pct / 10 != lastPct / 10) {
            out << "  " << pct << "%\n";
            out.flush();
        }
        lastPct = pct;
    });
    QObject::connect(&ex, &Exporter::finished, [&](bool ok, const QString &msg) {
        out << msg << "\n";
        out.flush();
        if (!ok)
            rc = 1;
        app.quit();
    });

    if (args.value(0) == "--convert") {
        if (args.size() < 2) {
            err << "Usage: reelcut_cli --convert FILE.webm ...\n";
            return 2;
        }
        for (const QString &f : args.mid(1)) {
            const QString path = QFileInfo(f).absoluteFilePath();
            const QString target = convertOutputPath(path);
            const ExportPlan plan = buildConvertPlan(media::probe(ffprobe, path), target);
            if (!plan.error.isEmpty()) {
                err << f << ": " << plan.error << "\n";
                err.flush();
                rc = 1;
                continue;
            }
            lastPct = -1;
            ex.start(ffmpeg, plan, target);
            app.exec();
        }
        return rc;
    }

    ExportMode mode = ExportMode::Auto;
    bool snap = false;
    QString outPath;
    QVector<CliClip> clips;
    for (int i = 0; i < args.size(); ++i) {
        const QString &a = args[i];
        if (a == "--reencode") {
            mode = ExportMode::Reencode;
        } else if (a == "--snap") {
            snap = true;
        } else if (a == "-o" && i + 1 < args.size()) {
            outPath = QFileInfo(args[++i]).absoluteFilePath();
        } else if (a == "--speed" && i + 1 < args.size()) {
            // --speed A-B:S
            const QStringList p = args[++i].split(QLatin1Char(':'));
            double x, y;
            bool ok = false;
            const double s = p.size() == 2 ? p[1].toDouble(&ok) : 0;
            if (clips.isEmpty() || !ok || s < 0.1 || s > 16 || !parseRange(p[0], x, y)) {
                err << "Bad --speed (use A-B:S, speed 0.1 to 16, after a file)\n";
                return 2;
            }
            clips.last().keep = seg::setSpeed(clips.last().keep, x, y, s);
        } else if ((a == "--cut" || a == "--keep") && i + 1 < args.size()) {
            double x, y;
            if (clips.isEmpty() || !parseRange(args[++i], x, y)) {
                err << "Bad " << a << " (use A-B in seconds, after a file)\n";
                return 2;
            }
            CliClip &c = clips.last();
            c.keep = (a == "--cut") ? seg::removeRange(c.keep, x, y) : seg::keepOnly(c.keep, x, y);
        } else {
            CliClip c;
            c.info = media::probeWithKeyframes(ffprobe, QFileInfo(a).absoluteFilePath());
            if (!c.info.ok) {
                err << a << ": " << c.info.error << "\n";
                return 2;
            }
            c.keep = {{0, c.info.duration}};
            out << "Clip: " << a << "  " << media::formatTime(c.info.duration) << "  " << c.info.summary()
                << "  (" << c.info.keyframes.size() << " keyframes)\n";
            clips.append(c);
        }
    }
    if (clips.isEmpty() || outPath.isEmpty()) {
        err << "Usage: reelcut_cli [--reencode] [--snap] -o OUT.mp4 FILE [--cut A-B] [--keep A-B] [--speed A-B:S] ... FILE ...\n"
               "       reelcut_cli --convert FILE.webm ...\n";
        return 2;
    }

    QVector<PlanItem> items;
    for (CliClip &c : clips) {
        if (snap)
            c.keep = seg::snapToKeyframes(c.keep, c.info.keyframes, c.info.duration, c.info.frameDuration() * 0.5);
        for (const Segment &s : c.keep) {
            items.append({c.info, s});
            out << "  keep " << QFileInfo(c.info.path).fileName() << " " << media::formatTime(s.start) << " - "
                << media::formatTime(s.end) << (s.normalSpeed() ? QString() : "  at " + seg::speedLabel(s.speed)) << "\n";
        }
    }

    QTemporaryDir tmp(QFileInfo(outPath).absolutePath() + "/.reelcut-XXXXXX");
    const ExportPlan plan = buildPlan(items, mode, outPath, tmp.path());
    if (!plan.error.isEmpty()) {
        err << plan.error << "\n";
        return 1;
    }
    out << (plan.lossless ? "LOSSLESS (stream copy): " : "RE-ENCODE (H.264/AAC): ") << plan.why << "\n";
    out << "Output length " << media::formatTime(plan.outputDuration) << "\n";
    out.flush();

    ex.start(ffmpeg, plan, outPath);
    app.exec();
    return rc;
}
