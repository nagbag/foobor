#pragma once
#include "database.h"
#include <QTreeWidget>
#include <QTreeWidgetItem>
#include <QSettings>

#include "titleformat.h"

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

struct ColumnDef {
    QString name;
    QString pattern;
    Qt::Alignment alignment;
};

class PlaylistWidget : public QTreeWidget
{
    Q_OBJECT
public:
    explicit PlaylistWidget(QWidget *parent = nullptr);
    void setEntries(const QList<PlaylistEntry> &entries);
    void applySettings();
    QStringList filePaths() const;
    const PlaylistEntry *entryForItem(QTreeWidgetItem *item) const;
    void setCurrentRow(int gstIndex);

signals:
    void trackDoubleClicked(const QString &filePath, int playlistRow);
    void settingsRequested();

public slots:
    void updateEntryTags(int index, QHash<QString,QString> tags);

private slots:
    void saveHeaderState();

private:
    void rebuild();
    void refreshRow(int entryIndex);
    QString resolveFormat(const QString &fmt, const PlaylistEntry &e) const;
    void contextMenuEvent(QContextMenuEvent *event) override;

    QList<PlaylistEntry>         m_entries;
    QHash<QTreeWidgetItem*, int> m_itemToEntry;
    QList<ColumnDef>             m_columns;
    QString                      m_groupingFormat;
    bool                         m_rebuildPending = false;
};
