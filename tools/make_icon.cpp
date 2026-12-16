// Renders icons/reelcut.svg to PNGs and a multi-size Windows .ico (PNG-compressed entries).
//
//   make_icon <icons folder>
//
// Writes reelcut-<size>.png for 16, 24, 32, 48, 64, 128 and 256 px, and reelcut.ico
// with all of them. Run it again after changing the SVG; the outputs are kept in the repo, so a
// normal build does not need Qt Svg.

#include <QBuffer>
#include <QDataStream>
#include <QDir>
#include <QFile>
#include <QGuiApplication>
#include <QImage>
#include <QPainter>
#include <QSvgRenderer>
#include <QTextStream>

int main(int argc, char **argv)
{
    QGuiApplication app(argc, argv);
    QTextStream err(stderr);
    if (argc < 2) {
        err << "Usage: make_icon <icons folder>\n";
        return 2;
    }
    const QDir dir(QString::fromLocal8Bit(argv[1]));
    QSvgRenderer svg(dir.filePath("reelcut.svg"));
    if (!svg.isValid()) {
        err << "Could not read " << dir.filePath("reelcut.svg") << "\n";
        return 1;
    }

    const QList<int> sizes = {16, 24, 32, 48, 64, 128, 256};
    QList<QByteArray> pngs;
    for (int s : sizes) {
        QImage img(s, s, QImage::Format_ARGB32_Premultiplied);
        img.fill(Qt::transparent);
        QPainter p(&img);
        p.setRenderHint(QPainter::Antialiasing);
        p.setRenderHint(QPainter::SmoothPixmapTransform);
        svg.render(&p, QRectF(0, 0, s, s));
        p.end();
        img.save(dir.filePath(QStringLiteral("reelcut-%1.png").arg(s)));
        QByteArray data;
        QBuffer buf(&data);
        buf.open(QIODevice::WriteOnly);
        img.save(&buf, "PNG");
        pngs << data;
    }

    // ICO: ICONDIR, then one ICONDIRENTRY per image, then the PNG data.
    QFile ico(dir.filePath("reelcut.ico"));
    if (!ico.open(QIODevice::WriteOnly)) {
        err << "Could not write " << ico.fileName() << "\n";
        return 1;
    }
    QDataStream out(&ico);
    out.setByteOrder(QDataStream::LittleEndian);
    out << quint16(0) << quint16(1) << quint16(sizes.size());
    quint32 offset = 6 + 16 * sizes.size();
    for (int i = 0; i < sizes.size(); ++i) {
        const int s = sizes[i];
        out << quint8(s >= 256 ? 0 : s) << quint8(s >= 256 ? 0 : s) // 0 means 256
            << quint8(0) << quint8(0)                                // no palette, reserved
            << quint16(1) << quint16(32)                             // planes, bits per pixel
            << quint32(pngs[i].size()) << offset;
        offset += pngs[i].size();
    }
    for (const QByteArray &d : pngs)
        out.writeRawData(d.constData(), d.size());
    QTextStream(stdout) << "Wrote " << ico.fileName() << " (" << sizes.size() << " sizes)\n";
    return 0;
}
