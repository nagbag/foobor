#include <QApplication>
#include <QSurfaceFormat>
#include <gst/gst.h>
#include "mainwindow.h"
#include "updater.h"

int main(int argc, char *argv[])
{
    gst_init(&argc, &argv);  // must be before QApplication
    qputenv("QT_MULTIMEDIA_PREFERRED_PLUGINS", "gstreamer"); // keep for any Qt multimedia remnants

#ifdef Q_OS_MACOS
    // The background shader is `#version 330 core`. macOS only hands out
    // GL 3.x+ to core-profile contexts (default is legacy 2.1), so ask for one
    // before any QOpenGLWidget exists.
    {
        QSurfaceFormat fmt;
        fmt.setVersion(3, 3);
        fmt.setProfile(QSurfaceFormat::CoreProfile);
        QSurfaceFormat::setDefaultFormat(fmt);
    }
#endif

    QApplication app(argc, argv);
    QCoreApplication::setOrganizationName("MusicPlayer");
    QCoreApplication::setApplicationName("musicplayer");
    QCoreApplication::setApplicationVersion(Updater::currentVersion());

    QIcon appIcon;
    appIcon.addFile(":/icons/logo-128.png");
    appIcon.addFile(":/icons/logo-256.png");
    app.setWindowIcon(appIcon);

    MainWindow w;
    w.show();
    return app.exec();
}
