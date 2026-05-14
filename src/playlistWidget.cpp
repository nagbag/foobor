#include "playlistWidget.h"
// #include "settingsWindow.h"
#include <QContextMenuEvent>
#include <QMenu>
#include <QAction>
#include <QHeaderView>
#include <QSettings>
#include <QRegularExpression>

PlaylistWidget::PlaylistWidget(QWidget *parent)
    : QTreeWidget(parent)
{
    setRootIsDecorated(false);
    setSelectionBehavior(QAbstractItemView::SelectRows);
    setSelectionMode(QAbstractItemView::SingleSelection);
    setAlternatingRowColors(false);
    header()->setStretchLastSection(true);
    header()->setSectionsMovable(false);

    connect(this, &QTreeWidget::itemDoubleClicked,
            this, [this](QTreeWidgetItem *item, int /*col*/) {
                auto it = m_itemToEntry.find(item);
                if (it == m_itemToEntry.end()) return; // header row
                int entryIdx = it.value();
                // gstIndex = entryIdx (entries are tracks only, no headers)
                emit trackDoubleClicked(m_entries[entryIdx].filePath, entryIdx);
            });

    setStyleSheet(
        "QTreeWidget { "
        "  background: transparent; "
        "  color: #e0e0e0; "
        "  border: none; "
        "}"
        "QTreeWidget::item { "
        "  padding: 2px 0; "
        "  color: #e0e0e0; "
        "}"
        "QTreeWidget::item:selected { "
        "  background: rgba(255,255,255,0.15); "
        "  color: #ffffff; "
        "}"
        "QTreeWidget::item:hover:!selected { "
        "  background: rgba(255,255,255,0.07); "
        "}"
        "QHeaderView::section { "
        "  background: rgba(0,0,0,0.4); "
        "  color: #aaa; "
        "  border: none; "
        "  padding: 3px 6px; "
        "}"
        );

    applySettings();
}

void PlaylistWidget::applySettings()
{
    QSettings s("MusicPlayer", "musicplayer");
    m_groupingFormat = s.value("playlist/groupingFormat", "%album% (%year%)").toString();
    m_showTrackNum   = s.value("playlist/col_tracknum", true).toBool();
    m_showTitle      = s.value("playlist/col_title",    true).toBool();
    m_showArtist     = s.value("playlist/col_artist",   true).toBool();
    m_showAlbum      = s.value("playlist/col_album",    true).toBool();
    m_showDuration   = s.value("playlist/col_duration", true).toBool();
    rebuild();
}

void PlaylistWidget::setEntries(const QList<PlaylistEntry> &entries)
{
    m_entries = entries;
    rebuild();
}

QStringList PlaylistWidget::filePaths() const
{
    QStringList paths;
    for (const auto &e : m_entries)
        paths << e.filePath;
    return paths;
}

const PlaylistEntry *PlaylistWidget::entryForItem(QTreeWidgetItem *item) const
{
    auto it = m_itemToEntry.constFind(item);
    if (it == m_itemToEntry.constEnd()) return nullptr;
    return &m_entries[it.value()];
}

void PlaylistWidget::setCurrentRow(int gstIndex)
{
    for (auto it = m_itemToEntry.begin(); it != m_itemToEntry.end(); ++it) {
        if (it.value() == gstIndex) {
            setCurrentItem(it.key());
            scrollToItem(it.key());
            return;
        }
    }
}

// ---------------------------------------------------------------------------
void PlaylistWidget::updateColumns()
{
    // Build column list based on settings
    QStringList headers;
    m_colTrackNum = m_colTitle = m_colArtist = m_colAlbum = m_colDuration = -1;
    int col = 0;
    if (m_showTrackNum) { m_colTrackNum = col++; headers << "#"; }
    if (m_showTitle)    { m_colTitle    = col++; headers << "Title"; }
    if (m_showArtist)   { m_colArtist   = col++; headers << "Artist"; }
    if (m_showAlbum)    { m_colAlbum    = col++; headers << "Album"; }
    if (m_showDuration) { m_colDuration = col++; headers << "Duration"; }

    setColumnCount(col);
    setHeaderLabels(headers);

    if (m_colTrackNum >= 0) header()->setSectionResizeMode(m_colTrackNum, QHeaderView::ResizeToContents);
    if (m_colTitle    >= 0) header()->setSectionResizeMode(m_colTitle,    QHeaderView::Stretch);
    if (m_colArtist   >= 0) header()->setSectionResizeMode(m_colArtist,   QHeaderView::ResizeToContents);
    if (m_colAlbum    >= 0) header()->setSectionResizeMode(m_colAlbum,    QHeaderView::ResizeToContents);
    if (m_colDuration >= 0) header()->setSectionResizeMode(m_colDuration, QHeaderView::ResizeToContents);
}

void PlaylistWidget::rebuild()
{
    clear();
    m_itemToEntry.clear();
    updateColumns();
    if (m_entries.isEmpty()) return;

    // Group entries by resolved grouping format string
    QString lastGroup;
    for (int i = 0; i < m_entries.size(); ++i) {
        const PlaylistEntry &e = m_entries[i];
        QString group = resolveFormat(m_groupingFormat, e);

        if (group != lastGroup) {
            lastGroup = group;
            auto *header = new QTreeWidgetItem(this);
            header->setText(0, group);
            header->setFirstColumnSpanned(true);
            header->setForeground(0, QColor("#ffffff"));
            header->setBackground(0, QColor(255, 255, 255, 18));
            QFont f = header->font(0);
            f.setBold(true);
            f.setPointSize(f.pointSize() + 1);
            header->setFont(0, f);
            header->setFlags(Qt::ItemIsEnabled); // not selectable
            header->setForeground(0, QColor("#aaa"));
        }

        auto *row = new QTreeWidgetItem(this);
        if (m_colTrackNum >= 0) row->setText(m_colTrackNum, e.trackNumber > 0 ? QString::number(e.trackNumber) : "");
        if (m_colTitle    >= 0) row->setText(m_colTitle,    e.title);
        if (m_colArtist   >= 0) row->setText(m_colArtist,   e.artist);
        if (m_colAlbum    >= 0) row->setText(m_colAlbum,    e.album);
        if (m_colDuration >= 0) row->setText(m_colDuration, formatMs(e.durationMs));
        if (m_colTrackNum >= 0) row->setTextAlignment(m_colTrackNum, Qt::AlignRight | Qt::AlignVCenter);
        if (m_colDuration >= 0) row->setTextAlignment(m_colDuration, Qt::AlignRight | Qt::AlignVCenter);

        m_itemToEntry[row] = i;
    }


    expandAll();
}

QString PlaylistWidget::resolveFormat(const QString &fmt, const PlaylistEntry &e) const
{
    QString out = fmt;
    // Known tags first
    out.replace("%title%",     e.title);
    out.replace("%artist%",    e.artist);
    out.replace("%album%",     e.album);
    out.replace("%year%",      e.year > 0 ? QString::number(e.year) : "");
    out.replace("%genre%",     e.genre);
    out.replace("%track%",     e.trackNumber > 0 ? QString::number(e.trackNumber) : "");
    out.replace("%disc%",      e.discNumber > 1  ? QString::number(e.discNumber)  : "");
    out.replace("%duration%",  formatMs(e.durationMs));
    out.replace("%playcount%", QString::number(e.playCount));

    // Any remaining %tag% — look up in extraTags
    static QRegularExpression re("%([a-z0-9_]+)%");
    QRegularExpressionMatchIterator it = re.globalMatch(out);
    // Collect replacements first to avoid iterator invalidation
    QList<QPair<QString,QString>> replacements;
    while (it.hasNext()) {
        QRegularExpressionMatch m = it.next();
        QString placeholder = m.captured(0);           // e.g. "%composer%"
        QString key         = m.captured(1).toLower(); // e.g. "composer"
        QString val         = e.extraTags.value(key, "");
        replacements.append({placeholder, val});
    }
    for (const auto &r : replacements)
        out.replace(r.first, r.second);

    return out;
}

QString PlaylistWidget::formatMs(int ms) const
{
    int secs = ms / 1000;
    return QString("%1:%2").arg(secs / 60).arg(secs % 60, 2, 10, QChar('0'));
}

void PlaylistWidget::contextMenuEvent(QContextMenuEvent *event)
{
    QMenu menu(this);
    QAction *settingsAct = menu.addAction("Playlist Settings…");
    connect(settingsAct, &QAction::triggered, this, &PlaylistWidget::settingsRequested);
    menu.exec(event->globalPos());
}
void PlaylistWidget::updateEntryTags(int index, QHash<QString,QString> tags)
{
    if (index < 0 || index >= m_entries.size()) return;
    m_entries[index].extraTags = tags;

    // If grouping format uses an extra tag, a full rebuild is needed;
    // otherwise just refresh the row text.
    bool groupingUsesExtraTag = false;
    for (const QString &key : tags.keys()) {
        if (m_groupingFormat.contains("%" + key + "%")) {
            groupingUsesExtraTag = true;
            break;
        }
    }
    if (groupingUsesExtraTag)
        rebuild();
    else
        refreshRow(index);
}

void PlaylistWidget::refreshRow(int entryIndex)
{
    // Find the QTreeWidgetItem for this entry index and update its text
    for (auto it = m_itemToEntry.begin(); it != m_itemToEntry.end(); ++it) {
        if (it.value() == entryIndex) {
            const PlaylistEntry &e = m_entries[entryIndex];
            QTreeWidgetItem *row = it.key();
            if (m_colTrackNum >= 0) row->setText(m_colTrackNum, e.trackNumber > 0 ? QString::number(e.trackNumber) : "");
            if (m_colTitle    >= 0) row->setText(m_colTitle,    e.title);
            if (m_colArtist   >= 0) row->setText(m_colArtist,   e.artist);
            if (m_colAlbum    >= 0) row->setText(m_colAlbum,    e.album);
            if (m_colDuration >= 0) row->setText(m_colDuration, formatMs(e.durationMs));
            return;
        }
    }
}
