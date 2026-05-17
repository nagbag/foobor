#pragma once
#include <QObject>
#include <QPixmap>

class CoverLoader : public QObject
{
    Q_OBJECT
public:
    explicit CoverLoader(QObject *parent = nullptr) : QObject(parent) {}

public slots:
    void loadCovers(const QList<QPair<int, QString>> &albumArtPaths)
    {
        for (const auto &pair : albumArtPaths) {
            QImage img(pair.second);
            if (!img.isNull())
                emit coverReady(pair.first, img.scaled(120, 120, Qt::KeepAspectRatio, Qt::SmoothTransformation));
            else
                emit coverReady(pair.first, QImage());
        }
    }

signals:
    void coverReady(int albumId, QImage image);
};
