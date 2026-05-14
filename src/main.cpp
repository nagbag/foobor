#include <QApplication>
#include <gst/gst.h>
#include "mainwindow.h"

int main(int argc, char *argv[])
{
    gst_init(&argc, &argv);  // must be before QApplication
    qputenv("QT_MULTIMEDIA_PREFERRED_PLUGINS", "gstreamer"); // keep for any Qt multimedia remnants

    QApplication app(argc, argv);
    QCoreApplication::setOrganizationName("MusicPlayer");
    QCoreApplication::setApplicationName("musicplayer");

    MainWindow w;
    w.show();
    return app.exec();
}
