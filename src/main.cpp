#include "mainwindow.h"
#include <QApplication>
#include <QStandardPaths>
#include <QDir>

int main(int argc, char *argv[])
{
    qputenv("QT_MULTIMEDIA_PREFERRED_PLUGINS", "gstreamer");
    QApplication app(argc, argv);
    app.setOrganizationName("MusicPlayer");
    app.setApplicationName("musicplayer");

    // Make sure the data directory exists before we try to open the database
    QDir().mkpath(QStandardPaths::writableLocation(QStandardPaths::AppDataLocation));

    MainWindow w;
    w.show();

    return app.exec();
}
