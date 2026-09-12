#include "browserwidget.h"

#include <QMenu>
#include <QAction>
#include <QActionGroup>
#include <QHeaderView>
#include <QSettings>
#include <QApplication>

// UserRole data on each item:
static const int kRoleSummaryId = Qt::UserRole;       // int, -1 = not a summary row
static const int kRoleFieldValues = Qt::UserRole + 1; // QStringList, values in column order

// ---------------------------------------------------------------------------
// Static helpers
// ---------------------------------------------------------------------------
QString BrowserWidget::fieldLabel(Field f)
{
    switch (f) {
    case Field::AlbumArtist: return "Album Artist";
    case Field::Artist:      return "Artist";
    case Field::Genre:       return "Genre";
    case Field::Year:        return "Year";
    case Field::Folder:      return "Folder";
    }
    return {};
}

QString BrowserWidget::fieldName(Field f)
{
    switch (f) {
    case Field::AlbumArtist: return "album_artist";
    case Field::Artist:      return "artist";
    case Field::Genre:       return "genre";
    case Field::Year:        return "year";
    case Field::Folder:      return "folder";
    }
    return {};
}

BrowserWidget::Field BrowserWidget::fieldFromName(const QString &name)
{
    if (name == "album_artist") return Field::AlbumArtist;
    if (name == "artist")       return Field::Artist;
    if (name == "genre")        return Field::Genre;
    if (name == "year")         return Field::Year;
    return Field::Folder;
}

// ---------------------------------------------------------------------------
BrowserWidget::BrowserWidget(QWidget *parent)
    : QTreeWidget(parent)
{
    // Default: single Album Artist column.
    m_activeFields << Field::AlbumArtist;

    setRootIsDecorated(false);
    setSelectionBehavior(QAbstractItemView::SelectRows);
    setSelectionMode(QAbstractItemView::SingleSelection);
    setAlternatingRowColors(false);
    header()->setStretchLastSection(true);
    header()->setSectionsMovable(true);
    header()->setContextMenuPolicy(Qt::CustomContextMenu);

    // Right-click on header → our menu.
    connect(header(), &QHeaderView::customContextMenuRequested,
            this, [this](const QPoint &pos){
                QMenu menu(this);
                buildMenu(&menu);
                menu.exec(header()->mapToGlobal(pos));
            });

    connect(header(), &QHeaderView::sectionMoved,   this, &BrowserWidget::saveHeaderState);
    connect(header(), &QHeaderView::sectionResized, this, &BrowserWidget::saveHeaderState);


    connect(this, &QTreeWidget::currentItemChanged,
            this, &BrowserWidget::onCurrentItemChanged);

    setStyleSheet(
        "QTreeWidget {"
        "  background: transparent;"
        "  color: #e0e0e0;"
        "  border: none;"
        "}"
        "QTreeWidget::item {"
        "  padding: 2px 0;"
        "  color: #e0e0e0;"
        "}"
        "QTreeWidget::item:selected {"
        "  background: rgba(255,255,255,0.15);"
        "  color: #ffffff;"
        "}"
        "QTreeWidget::item:hover:!selected {"
        "  background: rgba(255,255,255,0.07);"
        "}"
        "QHeaderView::section {"
        "  background: rgba(0,0,0,0.4);"
        "  color: #aaa;"
        "  border: none;"
        "  padding: 3px 6px;"
        "}"
        );
}

// ---------------------------------------------------------------------------
// Public interface
// ---------------------------------------------------------------------------
void BrowserWidget::populate(const QList<QStringList> &rows)
{
    m_rowCache = rows;
    rebuild(rows);
}

// ---------------------------------------------------------------------------
// Menu
// ---------------------------------------------------------------------------
void BrowserWidget::buildMenu(QMenu *menu)
{
    // Album Artist and Artist (per-track, multi-artist-tagging aware) are
    // exposed. Genre/Year/Folder remain implemented but hidden — add them
    // back to this list when ready.
    const QList<Field> allFields = {
        Field::AlbumArtist, Field::Artist
        // Field::Genre, Field::Year, Field::Folder
    };

    // ── Columns submenu ───────────────────────────────────────────────────
    QMenu *colMenu = menu->addMenu("Columns");

    for (Field f : allFields) {
        auto *act = colMenu->addAction(fieldLabel(f));
        act->setCheckable(true);
        act->setChecked(m_activeFields.contains(f));
        connect(act, &QAction::triggered, this, [this, f]{ toggleField(f); });
    }


    // ── Display submenu ───────────────────────────────────────────────────
    QMenu *displayMenu = menu->addMenu("Display");

    auto *colViewAct = displayMenu->addAction("Columns");
    colViewAct->setCheckable(true);
    colViewAct->setChecked(true);   // only mode implemented for now
    colViewAct->setEnabled(false);  // stub — keeps it checked, not interactive yet

    displayMenu->addAction("Art (Bottom Labels)")->setEnabled(false);   // stubs
    displayMenu->addAction("Art (Right Labels)")->setEnabled(false);
    displayMenu->addAction("Art (No Labels)")->setEnabled(false);

    menu->addSeparator();

    // ── Summary items ─────────────────────────────────────────────────────
    auto *allAct = menu->addAction("Summary Item – All");
    allAct->setCheckable(true);
    allAct->setChecked(m_summaryAll);
    connect(allAct, &QAction::triggered, this, [this](bool checked){
        m_summaryAll = checked;
        rebuild(m_rowCache);
        saveState();
    });

    auto *recentAct = menu->addAction("Summary Item – Recently Added");
    recentAct->setCheckable(true);
    recentAct->setChecked(m_summaryRecent);
    connect(recentAct, &QAction::triggered, this, [this](bool checked){
        m_summaryRecent = checked;
        rebuild(m_rowCache);
        saveState();
    });

    auto *releaseAct = menu->addAction("Summary Item – Recently Released");
    releaseAct->setCheckable(true);
    releaseAct->setChecked(m_summaryRelease);
    connect(releaseAct, &QAction::triggered, this, [this](bool checked){
        m_summaryRelease = checked;
        rebuild(m_rowCache);
        saveState();
    });
}

// ---------------------------------------------------------------------------
void BrowserWidget::toggleField(Field f)
{
    if (!m_multiColumn) {
        // Single-select mode: replace whatever is active with f.
        m_activeFields.clear();
        m_activeFields << f;
    } else {
        // Multi-column mode: toggle.
        if (m_activeFields.contains(f)) {
            if (m_activeFields.size() == 1) return; // always keep at least one
            m_activeFields.removeAll(f);
        } else {
            m_activeFields << f;
        }
    }

    saveState();
    emit fieldsChanged(); // MainWindow re-queries DB and calls populate()
}

// ---------------------------------------------------------------------------
void BrowserWidget::setMultiColumn(bool on)
{
    // Can only turn off if currently 0 or 1 field active (guard is also in
    // menu — button is greyed when >= 3 — but guard here too for safety).
    if (!on && m_activeFields.size() > 1) return;
    m_multiColumn = on;
    saveState();
    // No DB re-query needed; the data doesn't change, only selection behaviour.
    rebuild(m_rowCache);
}

// ---------------------------------------------------------------------------
// List building
// ---------------------------------------------------------------------------
void BrowserWidget::rebuild(const QList<QStringList> &rows)
{
    setUpdatesEnabled(false);
    clear();

    // Set up column headers.
    setColumnCount(m_activeFields.size());
    QStringList headers;
    for (Field f : m_activeFields)
        headers << fieldLabel(f);
    setHeaderLabels(headers);

    for (int i = 0; i < m_activeFields.size(); ++i)
        header()->setSectionResizeMode(i, QHeaderView::Interactive);

    // Restore header column order/widths if saved.
    QSettings s("MusicPlayer", "musicplayer");
    QByteArray hstate = s.value("browser/headerState").toByteArray();
    if (!hstate.isEmpty())
        header()->restoreState(hstate);
    header()->setSectionsMovable(true);

    // Summary rows at top.
    addSummaryRows();

    // Data rows.
    for (const QStringList &vals : rows) {
        auto *item = new QTreeWidgetItem(this);
        item->setData(0, kRoleSummaryId, -1);
        item->setData(0, kRoleFieldValues, vals);
        for (int col = 0; col < qMin(vals.size(), m_activeFields.size()); ++col)
            item->setText(col, vals[col]);
    }

    setUpdatesEnabled(true);

    // Restore last session's selection, if any — one-shot, so it fires once
    // here (right after startup's real populate()) and never again.
    if (m_needsSelectionRestore) {
        m_needsSelectionRestore = false;

        QTreeWidgetItem *target = nullptr;
        if (m_pendingRestoreSummaryId >= 0) {
            for (int i = 0; i < topLevelItemCount() && !target; ++i) {
                QTreeWidgetItem *item = topLevelItem(i);
                if (item->data(0, kRoleSummaryId).toInt() == m_pendingRestoreSummaryId)
                    target = item;
            }
        } else if (!m_pendingRestoreValues.isEmpty()) {
            for (int i = 0; i < topLevelItemCount() && !target; ++i) {
                QTreeWidgetItem *item = topLevelItem(i);
                if (item->data(0, kRoleSummaryId).toInt() < 0 &&
                    item->data(0, kRoleFieldValues).toStringList() == m_pendingRestoreValues)
                    target = item;
            }
        }

        if (target)
            setCurrentItem(target);   // fires currentItemChanged -> selectionChanged, same as a real click
    }
}

// ---------------------------------------------------------------------------
void BrowserWidget::addSummaryRows()
{
    auto makeSummary = [&](const QString &label, int id) {
        auto *item = new QTreeWidgetItem(this);
        item->setData(0, kRoleSummaryId, id);
        item->setText(0, label);
        item->setFirstColumnSpanned(true);
        QFont f = item->font(0);
        f.setItalic(true);
        item->setFont(0, f);
        item->setForeground(0, QColor("#aaaaaa"));
    };

    if (m_summaryAll)     makeSummary("All", 0);
    if (m_summaryRecent)  makeSummary("Recently Added", 1);
    if (m_summaryRelease) makeSummary("Recently Released", 2);
}

// ---------------------------------------------------------------------------
// Current item changed — fires for mouse clicks, arrow-key navigation, and
// Qt's built-in type-ahead search, so keyboard jumps now behave the same
// as a click instead of just moving the highlight.
// ---------------------------------------------------------------------------
void BrowserWidget::onCurrentItemChanged(QTreeWidgetItem *current, QTreeWidgetItem * /*previous*/)
{
    if (!current) return;   // e.g. fires with nullptr during clear() in rebuild()

    int summaryId = current->data(0, kRoleSummaryId).toInt();
    if (summaryId >= 0) {
        // Summary row.
        m_lastSelectedSummaryId = summaryId;
        m_lastSelectedValues.clear();
        emit selectionChanged({}, summaryId);
        return;
    }

    QStringList vals = current->data(0, kRoleFieldValues).toStringList();
    m_lastSelectedSummaryId = -1;
    m_lastSelectedValues = vals;

    QMap<Field, QString> fieldValues;
    for (int i = 0; i < qMin(vals.size(), m_activeFields.size()); ++i)
        fieldValues[m_activeFields[i]] = vals[i];

    emit selectionChanged(fieldValues, -1);
}

// ---------------------------------------------------------------------------
// Persistence
// ---------------------------------------------------------------------------
void BrowserWidget::saveState()
{
    QSettings s("MusicPlayer", "musicplayer");
    QStringList fieldNames;
    for (Field f : m_activeFields)
        fieldNames << fieldName(f);
    s.setValue("browser/activeFields",   fieldNames);
    s.setValue("browser/summaryAll",     m_summaryAll);
    s.setValue("browser/summaryRecent",  m_summaryRecent);
    s.setValue("browser/summaryRelease", m_summaryRelease);

    s.setValue("browser/lastSelectionSummaryId", m_lastSelectedSummaryId);
    s.setValue("browser/lastSelectionValues",    m_lastSelectedValues);
}

void BrowserWidget::restoreState()
{
    QSettings s("MusicPlayer", "musicplayer");

    if (s.contains("browser/activeFields")) {
        QStringList names = s.value("browser/activeFields").toStringList();
        m_activeFields.clear();
        for (const QString &n : names)
            m_activeFields << fieldFromName(n);
        if (m_activeFields.isEmpty())
            m_activeFields << Field::AlbumArtist;
    }

    // Multiple Columns option removed — field checkboxes always behave as
    // a single-select switch now (see toggleField()'s !m_multiColumn branch).
    m_multiColumn    = false;
    m_summaryAll     = s.value("browser/summaryAll",     true).toBool();
    m_summaryRecent  = s.value("browser/summaryRecent",  true).toBool();
    m_summaryRelease = s.value("browser/summaryRelease", true).toBool();

    // One-shot: applied by the next rebuild() once real rows exist (during
    // MainWindow's startup populate()), then cleared regardless of outcome.
    m_pendingRestoreSummaryId = s.value("browser/lastSelectionSummaryId", -1).toInt();
    m_pendingRestoreValues    = s.value("browser/lastSelectionValues").toStringList();
    m_needsSelectionRestore   = (m_pendingRestoreSummaryId >= 0 || !m_pendingRestoreValues.isEmpty());
}

void BrowserWidget::saveHeaderState()
{
    QSettings s("MusicPlayer", "musicplayer");
    s.setValue("browser/headerState", header()->saveState());
}

// ---------------------------------------------------------------------------
void BrowserWidget::setActiveField(Field f)
{
    m_activeFields.clear();
    m_activeFields << f;
    saveState();
    emit fieldsChanged();
}

bool BrowserWidget::selectRowByValue(const QString &value)
{
    for (int i = 0; i < topLevelItemCount(); ++i) {
        QTreeWidgetItem *item = topLevelItem(i);
        if (item->data(0, kRoleSummaryId).toInt() >= 0)
            continue;   // skip summary rows (All / Recently Added / etc.)
        QStringList vals = item->data(0, kRoleFieldValues).toStringList();
        if (vals.size() == 1 && vals.first() == value) {
            setCurrentItem(item);   // fires currentItemChanged -> selectionChanged, same as a real click
            return true;
        }
    }
    return false;
}
