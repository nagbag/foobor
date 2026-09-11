#pragma once
#include "database.h"
#include <QTextBrowser>

class ArtistInfoWidget : public QTextBrowser
{
    Q_OBJECT
public:
    explicit ArtistInfoWidget(QWidget *parent = nullptr);

    void showBandPage(int artistId, Database *db);
    bool hasBandInfo(int artistId, Database *db);
    void showPersonPage(const QString &personName, Database *db);
    void clear();

signals:
    void personLinkClicked(const QString &personName);

private:
    void applyBaseStyle();
    QString renderBandPage(int artistId, Database *db, int year = 0, const QString &albumTitle = QString());
    QString renderPersonPage(const QString &personName, Database *db);
    int     m_currentArtistId = -1;
    Database *m_currentDb     = nullptr;
    QString m_currentAlbumTitle;

public slots:
    void filterToYear(int year, const QString &albumTitle = QString());   // 0 = show all

};
