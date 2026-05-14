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

    connect(header(), &QHeaderView::sectionMoved,   this, &PlaylistWidget::saveHeaderState);
    connect(header(), &QHeaderView::sectionResized, this, &PlaylistWidget::saveHeaderState);

    applySettings();
}

void PlaylistWidget::applySettings()
{
    QSettings s("MusicPlayer", "musicplayer");

    // Read grouping — use first grouping scheme
    int grpCount = s.beginReadArray("playlist/groupings");
    if (grpCount > 0) {
        s.setArrayIndex(0);
        m_groupingFormat = s.value("pattern", "%album% (%year%)").toString();
    } else {
        m_groupingFormat = "%album% (%year%)";
    }
    s.endArray();

    // Read columns
    m_columns.clear();
    int colCount = s.beginReadArray("playlist/columns");
    if (colCount == 0) {
        s.endArray();
        // Defaults matching the settings UI defaults
        m_columns = {
                     { "#",        "%track%",    Qt::AlignCenter },
                     { "Title",    "%title%",    Qt::AlignLeft   },
                     { "Artist",   "%artist%",   Qt::AlignLeft   },
                     { "Album",    "%album%",    Qt::AlignLeft   },
                     { "Duration", "%duration%", Qt::AlignLeft   },
                     };
    } else {
        for (int i = 0; i < colCount; ++i) {
            s.setArrayIndex(i);
            ColumnDef cd;
            cd.name    = s.value("name").toString();
            cd.pattern = s.value("pattern").toString();
            QString align = s.value("alignment", "Left").toString();
            if (align == "Center")      cd.alignment = Qt::AlignCenter;
            else if (align == "Right")  cd.alignment = Qt::AlignRight;
            else                        cd.alignment = Qt::AlignLeft;
            m_columns.append(cd);
        }
        s.endArray();
    }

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


void PlaylistWidget::rebuild()
{
    clear();
    m_itemToEntry.clear();

    // Build columns from m_columns
    setColumnCount(m_columns.size());
    QStringList headers;
    for (const ColumnDef &cd : m_columns)
        headers << cd.name;
    setHeaderLabels(headers);

    for (int i = 0; i < m_columns.size(); ++i)
        header()->setSectionResizeMode(i, QHeaderView::Interactive);

    // Restore saved header state
    QSettings s("MusicPlayer", "musicplayer");
    QByteArray state = s.value("playlist/headerState").toByteArray();
    if (!state.isEmpty())
        header()->restoreState(state);

    header()->setSectionsMovable(true);

    if (m_entries.isEmpty()) return;

    QString lastGroup;
    for (int i = 0; i < m_entries.size(); ++i) {
        const PlaylistEntry &e = m_entries[i];
        QString group = resolveFormat(m_groupingFormat, e);

        if (group != lastGroup) {
            lastGroup = group;
            auto *hdr = new QTreeWidgetItem(this);
            hdr->setText(0, group);
            hdr->setFirstColumnSpanned(true);
            QFont f = hdr->font(0);
            f.setBold(true);
            f.setPointSize(f.pointSize() + 1);
            hdr->setFont(0, f);
            hdr->setFlags(Qt::ItemIsEnabled);
            hdr->setForeground(0, QColor("#ffffff"));
            hdr->setBackground(0, QColor(255, 255, 255, 18));
        }

        auto *row = new QTreeWidgetItem(this);
        for (int col = 0; col < m_columns.size(); ++col) {
            QString text = resolveFormat(m_columns[col].pattern, e);
            row->setText(col, text);
            row->setTextAlignment(col, m_columns[col].alignment | Qt::AlignVCenter);
        }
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
    for (auto it = m_itemToEntry.begin(); it != m_itemToEntry.end(); ++it) {
        if (it.value() == entryIndex) {
            const PlaylistEntry &e = m_entries[entryIndex];
            QTreeWidgetItem *row = it.key();
            for (int col = 0; col < m_columns.size(); ++col)
                row->setText(col, resolveFormat(m_columns[col].pattern, e));
            return;
        }
    }
}
void PlaylistWidget::saveHeaderState()
{
    QSettings s("MusicPlayer", "musicplayer");
    s.setValue("playlist/headerState", header()->saveState());
}
