#pragma once

#include <QTreeWidget>
#include <QTreeWidgetItem>
#include <QList>
#include <QMap>
#include <QStringList>

// BrowserWidget — the left-panel browser.
//
// A single QTreeWidget that shows distinct value combinations of one or more
// fields (Album Artist, Artist, Genre, Year, Folder).  A unified right-click
// menu on the header controls which fields are active and the display mode.
//
// Rows are unique combinations of the active fields.  Clicking a row emits
// selectionChanged() with a field→value map that MainWindow uses to filter
// the album grid.  Special "summary" rows (All, Recently Added, Recently
// Released) always appear at the top when their menu toggle is on.
//
// Persistence keys (QSettings "MusicPlayer"/"musicplayer"):
//   browser/activeFields   QStringList  e.g. ["album_artist", "year"]
//   browser/multiColumn    bool
//   browser/summaryAll     bool
//   browser/summaryRecent  bool
//   browser/summaryRelease bool
//   browser/headerState    QByteArray

class BrowserWidget : public QTreeWidget
{
    Q_OBJECT

public:
    // Must stay in sync with fieldName() / fieldLabel() below.
    enum class Field { AlbumArtist, Artist, Genre, Year, Folder };

    static QString fieldLabel(Field f);
    static QString fieldName(Field f);   // DB column expression key
    static Field   fieldFromName(const QString &name);

    explicit BrowserWidget(QWidget *parent = nullptr);

    // Called by MainWindow after the DB is ready.  Populates the list.
    void populate(const QList<QStringList> &rows);

    // Persist / restore column widths + active field state.
    void saveState();
    void restoreState();

    // Switches browsing to a single field (replacing whatever was active)
    // and requests a re-query — used for programmatic navigation (e.g. a
    // band-member link jumping to that artist's own page). fieldsChanged
    // is a direct-connection signal, so by the time this call returns,
    // MainWindow has already re-queried and called populate() with fresh
    // rows for the new field.
    void setActiveField(Field f);

    // Selects the row whose sole active-field value exactly matches
    // `value` (case-sensitive, matching Database's own lookups) — call
    // after setActiveField() so the right rows exist to search. Returns
    // false, selecting nothing, if no row matches (e.g. this artist has no
    // track_artists links yet).
    bool selectRowByValue(const QString &value);

    // Current active fields in display order.
    QList<Field> activeFields() const { return m_activeFields; }

    // True if "All" summary row is checked.
    bool summaryAllEnabled()     const { return m_summaryAll; }
    bool summaryRecentEnabled()  const { return m_summaryRecent; }
    bool summaryReleaseEnabled() const { return m_summaryRelease; }

signals:
    // Emitted when the user clicks a data row.
    // map: field → value for each active column.
    // For summary rows the map is empty and summaryId carries the type:
    //   0 = All, 1 = Recently Added, 2 = Recently Released
    void selectionChanged(QMap<BrowserWidget::Field, QString> fieldValues, int summaryId);

    // Emitted whenever the active field set changes so MainWindow can
    // re-query the DB and call populate().
    void fieldsChanged();

private slots:
    void onCurrentItemChanged(QTreeWidgetItem *current, QTreeWidgetItem *previous);
    void saveHeaderState();

private:
    // ── Menu actions ──────────────────────────────────────────────────────
    void buildMenu(QMenu *menu);
    void toggleField(Field f);
    void setMultiColumn(bool on);

    // ── List building ─────────────────────────────────────────────────────
    void rebuild(const QList<QStringList> &rows);
    void addSummaryRows();

    // ── State ─────────────────────────────────────────────────────────────
    QList<Field>      m_activeFields;   // ordered: index 0 = leftmost column
    bool              m_multiColumn   = false;
    bool              m_summaryAll     = true;
    bool              m_summaryRecent  = true;
    bool              m_summaryRelease = true;

    // Cache of the last row data so rebuild() can be called without a DB round-trip.
    QList<QStringList> m_rowCache;

    // ── Selection persistence ─────────────────────────────────────────────
    // Continuously updated on every selectionChanged so saveState() always
    // captures whatever's currently selected.
    int          m_lastSelectedSummaryId = -1;
    QStringList  m_lastSelectedValues;

    // One-shot restore applied by the next rebuild() after restoreState()
    // loads a saved selection — cleared regardless of whether a match is
    // found, so it never fights a later user selection.
    int          m_pendingRestoreSummaryId = -1;
    QStringList  m_pendingRestoreValues;
    bool         m_needsSelectionRestore = false;
};
