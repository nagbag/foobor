#pragma once
#include "database.h"
#include <QTextBrowser>

class ArtistInfoWidget : public QTextBrowser
{
    Q_OBJECT
public:
    explicit ArtistInfoWidget(QWidget *parent = nullptr);

    void showBandPage(int artistId, Database *db);
    void showPersonPage(const QString &personName, Database *db);
    void clear();

signals:
    void personLinkClicked(const QString &personName);

private:
    void applyBaseStyle();
    QString renderBandPage(int artistId, Database *db);
    QString renderPersonPage(const QString &personName, Database *db);
};
