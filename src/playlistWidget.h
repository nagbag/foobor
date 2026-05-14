#pragma once
#include "database.h"
#include <QTreeWidget>
#include <QTreeWidgetItem>
#include <QSettings>

struct PlaylistEntry {
    QString filePath;
    QString artPath;
    QString title;
    QString artist;
    QString album;
    QString genre;
    QHash<QString, QString> extraTags;

    int     trackNumber = 0;
    int     discNumber  = 1;
    int     durationMs  = 0;
    int     year        = 0;
    int     playCount   = 0;
};

class PlaylistWidget : public QTreeWidget
{
    Q_OBJECT
public:
    explicit PlaylistWidget(QWidget *parent = nullptr);

    void setEntries(const QList<PlaylistEntry> &entries);
    void applySettings();  // re-reads QSettings and rebuilds

    // Returns file paths in playlist order (headers skipped)
    QStringList filePaths() const;

    // Returns the entry for a given track item, or nullptr
    const PlaylistEntry *entryForItem(QTreeWidgetItem *item) const;

    void setCurrentRow(int gstIndex);

signals:
    void trackDoubleClicked(const QString &filePath, int playlistRow);
    void settingsRequested();

private:
    void rebuild();
    void updateColumns();
    QString resolveFormat(const QString &fmt, const PlaylistEntry &e) const;
    QString formatMs(int ms) const;
    void contextMenuEvent(QContextMenuEvent *event) override;

    void refreshRow(int entryIndex);

    QList<PlaylistEntry>    m_entries;
    // Maps tree item → entry index (for track rows only)
    QHash<QTreeWidgetItem*, int> m_itemToEntry;

    // Current settings (read from QSettings)
    QString m_groupingFormat;
    bool m_showTrackNum = true;
    bool m_showTitle    = true;
    bool m_showArtist   = true;
    bool m_showAlbum    = true;
    bool m_showDuration = true;

    // Column indices (-1 = hidden)
    int m_colTrackNum = -1;
    int m_colTitle    = -1;
    int m_colArtist   = -1;
    int m_colAlbum    = -1;
    int m_colDuration = -1;
public slots:
    void updateEntryTags(int index, QHash<QString,QString> tags);

};
