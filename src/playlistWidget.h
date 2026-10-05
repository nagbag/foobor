#pragma once
#include "database.h"
#include <QTreeWidget>
#include <QTreeWidgetItem>
#include <QSettings>
#include <QVector>
#include <QDataStream>

#include "titleformat.h"
class QMenu;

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
    double rgTrackGain = 0.0;
    double rgTrackPeak = 0.0;
    bool   hasRgTrackGain = false;
    double rgAlbumGain = 0.0;
    double rgAlbumPeak = 0.0;
    bool   hasRgAlbumGain = false;
};

// Persistence for "restore last playlist on startup" (MainWindow's
// save/restorePlaylistState). Field order must match exactly between the
// two operators. Defined in playlistWidget.cpp.
QDataStream &operator<<(QDataStream &out, const PlaylistEntry &e);
QDataStream &operator>>(QDataStream &in, PlaylistEntry &e);

struct ColumnDef {
    QString name;
    QString pattern;
    Qt::Alignment alignment;
    bool enabled = true;   // shown right now — toggled from the header menu
        // or the Settings "Show" checkbox, same list either
        // way. No separate "custom vs standard" concept.
};

class PlaylistWidget : public QTreeWidget
{
    Q_OBJECT
public:
    explicit PlaylistWidget(QWidget *parent = nullptr);
    void setEntries(const QList<PlaylistEntry> &entries);

    // Insert entries at a specific logical track index (not item index,
    // since group-header rows are skipped). Pass -1 to append.
    void insertEntries(const QList<PlaylistEntry> &entries, int atTrackIndex);

    void applySettings();
    QStringList filePaths() const;
    const PlaylistEntry *entryForItem(QTreeWidgetItem *item) const;

    QList<PlaylistEntry> entries() const { return m_entries; }

    QPair<int, qint64> selectionStats() const;

    void setCurrentRow(int gstIndex);

    // Default column set used to seed a fresh install (no playlist/columns
    // key saved yet) — the only place "the standard columns" are defined.
    // SettingsWindow's table uses this same list for its own first-run
    // population, so the two never drift. Every column m_columns will ever
    // hold — shown or hidden — starts from here; there's no separate
    // "custom" list.
    static QList<ColumnDef> defaultColumns();

    // All currently-enabled columns, in display order — what rebuild()
    // actually renders. m_columns holds every defined column, shown or not.
    QList<ColumnDef> visibleColumns() const;


    // Single source of truth for "can this file be dragged in" — by extension only.
    static bool isSupportedAudioFile(const QString &path);

signals:
    void trackDoubleClicked(const QString &filePath, int playlistRow);
    void settingsRequested();

    // Emitted whenever entries change (replace or insert) so the caller can
    // update the GStreamer playlist without polling.
    void entriesChanged();

    // Emitted when an album is dropped onto the playlist.
    // albumId: the album to insert. atTrackIndex: insertion point (0-based
    // track index, m_entries.size() means append).
    void albumDroppedAt(int albumId, int atTrackIndex);

    // Same, but for a multi-album rubber-band selection dragged from the
    // album grid. albumIds is already in on-screen order.
    void albumsDroppedAt(QList<int> albumIds, int atTrackIndex);


    // Emitted when audio files are dropped from an external file manager.
    // Only paths that passed isSupportedAudioFile() and exist on disk.
    void filesDroppedAt(QStringList filePaths, int atTrackIndex);

    // Emitted for Tags → Edit… — one or more files, in selection order.
    void editTagsRequested(const QStringList &filePaths);


public slots:
    void updateEntryTags(int index, QHash<QString,QString> tags);
    void invertSelection();
    void removeSelected();

    // Applies a completed tag edit (from TagEditorDialog, via MainWindow)
    // to every playlist row showing this file — there can be more than one
    // if the same track is in the playlist twice.
    void applyTagEdit(const QString &filePath, const QHash<QString,QString> &tags);

private slots:
    void saveHeaderState();

protected:
    void dragEnterEvent(QDragEnterEvent *event) override;
    void dragMoveEvent(QDragMoveEvent  *event) override;
    void dragLeaveEvent(QDragLeaveEvent *event) override;
    void dropEvent(QDropEvent          *event) override;
    void paintEvent(QPaintEvent        *event) override;
    void startDrag(Qt::DropActions supportedActions) override;
    void keyPressEvent(QKeyEvent *event) override;

private:
    void rebuild();
    void refreshRow(int entryIndex);
    void applyCurrentEntrySelection();
    QString resolveFormat(const QString &fmt, const PlaylistEntry &e, int entryIndex = -1) const;
    void contextMenuEvent(QContextMenuEvent *event) override;
    void buildCopyMenu(QMenu &parentMenu, const QList<int> &indices);

    // Extends selection/hover background into the gap right of the last
    // column when columns don't fill the viewport — see constructor's
    // setStretchLastSection(false) for why that gap can now exist.
    void drawRow(QPainter *painter, const QStyleOptionViewItem &option,
                 const QModelIndex &index) const override;

    // Header right-click menu — same enabled/disabled list as the Settings
    // dialog's column table (m_columns), just shown as a checklist.
    void buildHeaderMenu(QMenu *menu);
    void toggleColumnEnabled(int index);
    void saveColumnsToSettings();

    // Returns the track-entry index where a drop at viewport position `pos`
    // should insert. 0 = before first track, m_entries.size() = after last.
    int dropTrackIndex(const QPoint &pos) const;
    void moveEntries(QList<int> indices, int targetIdx);

    QList<PlaylistEntry>         m_entries;
    QHash<QTreeWidgetItem*, int> m_itemToEntry;

    // Reverse of m_itemToEntry: entry index -> item, O(1). Only rebuild()
    // writes it (same size/indices as m_entries); refreshRow(),
    // setCurrentRow(), applyCurrentEntrySelection() just read it.
    QVector<QTreeWidgetItem*>    m_entryToItem;

    QList<ColumnDef>             m_columns;
    QString                      m_groupingFormat;
    bool                         m_rebuildPending = false;

    // Entry index of the currently-playing track, kept in sync across
    // insert/move/remove so it always points at the right row. -1 = nothing
    // playing, or playing but not present in this playlist.
    int                          m_currentEntryIndex = -1;

    // Drop indicator state
    int  m_dropIndicatorIndex = -1; // track index, -1 = hidden
};
