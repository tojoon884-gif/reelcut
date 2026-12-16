#include "MainWindow.h"

#include <QApplication>
#include <QIcon>

int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    QApplication::setApplicationName("ReelCut");
    QIcon icon;
    for (int s : {16, 24, 32, 48, 64, 128, 256})
        icon.addFile(QStringLiteral(":/icons/reelcut-%1.png").arg(s), QSize(s, s));
    QApplication::setWindowIcon(icon);
    MainWindow w;
    w.show();
    // Files given on the command line (or dropped on the .exe) are added as clips.
    const QStringList files = app.arguments().mid(1);
    if (!files.isEmpty())
        w.addFiles(files);
    return app.exec();
}
