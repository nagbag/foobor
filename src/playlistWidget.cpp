#include "playlistWidget.h"
// #include "settingsWindow.h"
#include <QContextMenuEvent>
#include <QMenu>
#include <QAction>
#include <QGuiApplication>
#include <QClipboard>
#include <QSet>
#include <QItemSelectionModel>
#include <QHeaderView>
#include <QSettings>
#include <QRegularExpression>
#include <QElapsedTimer>
#include <QDragEnterEvent>
#include <QDragMoveEvent>
#include <QDragLeaveEvent>
#include <QDropEvent>
#include <QMimeData>
#include <QPainter>
#include <QScrollBar>
#include <algorithm>
#include <QDrag>
#include <QDataStream>
#include <QKeyEvent>
#include <QVariantAnimation>
#include <QStyle>
#include <QFileInfo>
#include <QUrl>
#include "scanner.h"

// Mime type we accept from the album grid
static const char *kAlbumMime = "application/x-albumid";
static const char *kAlbumsMime = "application/x-albumids";
static const char *kInternalMime = "application/x-playlist-rows";


bool PlaylistWidget::isSupportedAudioFile(const QString &path)
{
    return Scanner::isSupportedAudioFile(path);
}

// Cheap check for dragEnter/dragMove (fire on every mouse move): extension
// only, no disk access, stops at the first match.
static bool hasDroppableFiles(const QMimeData *mime)
{
    if (!mime || !mime->hasUrls()) return false;
    for (const QUrl &u : mime->urls())
        if (u.isLocalFile() && PlaylistWidget::isSupportedAudioFile(u.toLocalFile()))
            return true;
    return false;
}

// Full check, only used on the actual drop: local, exists, is a file
// (so folders are skipped for now), supported extension. Order preserved.
static QStringList audioPathsFromMime(const QMimeData *mime)
{
    QStringList out;
    if (!mime || !mime->hasUrls()) return out;
    for (const QUrl &u : mime->urls()) {
        if (!u.isLocalFile()) continue;
        const QString p = u.toLocalFile();
        if (QFileInfo(p).isFile() && PlaylistWidget::isSupportedAudioFile(p))
            out << p;
    }
    return out;
}

// The "Playing" indicator column — shared between applySettings()'s default
// column list, its one-time migration for older configs, and the new
// header-menu catalog (knownColumns()) below.
static const ColumnDef kPlayingColumn = { "Playing", "$if(%isplaying%,⏵,)", Qt::AlignCenter };

// ---------------------------------------------------------------------------
// PlaylistEntry serialization — used to persist the playlist across restarts
// (see MainWindow::saveLayout / restorePlaylistState). QHash<QString,QString>
// streams natively via Qt; every other field is a plain value type.
QDataStream &operator<<(QDataStream &out, const PlaylistEntry &e)
{
    out << e.filePath << e.artPath << e.title << e.artist << e.album << e.genre
        << e.extraTags << e.trackNumber << e.discNumber << e.durationMs << e.year
        << e.playCount << e.rgTrackGain << e.rgTrackPeak << e.hasRgTrackGain
        << e.rgAlbumGain << e.rgAlbumPeak << e.hasRgAlbumGain;
    return out;
}

QDataStream &operator>>(QDataStream &in, PlaylistEntry &e)
{
    in >> e.filePath >> e.artPath >> e.title >> e.artist >> e.album >> e.genre
        >> e.extraTags >> e.trackNumber >> e.discNumber >> e.durationMs >> e.year
        >> e.playCount >> e.rgTrackGain >> e.rgTrackPeak >> e.hasRgTrackGain
        >> e.rgAlbumGain >> e.rgAlbumPeak >> e.hasRgAlbumGain;
    return in;
}

// ---------------------------------------------------------------------------
// Header used only by the playlist — BrowserWidget's header is untouched.
// Two things, both scoped to this widget:
//   1. Column-boundary lines that fade in on hover, fade out afterwards.
//   2. Since setStretchLastSection is off (see constructor), fills the
//      strip right of the last section with the same background used for
//      sections, so a shrunk last column doesn't leave a mismatched patch.
class PlaylistHeaderView : public QHeaderView
{
public:
    explicit PlaylistHeaderView(Qt::Orientation orientation, QWidget *parent = nullptr)
        : QHeaderView(orientation, parent)
    {
        m_fadeAnim = new QVariantAnimation(this);
        connect(m_fadeAnim, &QVariantAnimation::valueChanged, this, [this](const QVariant &v){
            m_edgeOpacity = v.toReal();
            update();
        });
    }

protected:
    // QHeaderView is a QAbstractItemView/QAbstractScrollArea under the
    // hood, so mouse Enter/Leave land on its internal viewport() child
    // widget, not on this widget — enterEvent()/leaveEvent() overridden
    // here never fire. viewportEvent() is explicitly documented to see
    // every event sent to the viewport, Enter/Leave included, so that's
    // the actual hook point. (paintEvent() below is unaffected: Paint
    // events get a special-cased forward straight to paintEvent(), which
    // is why the column rendering itself already worked fine.)
    bool viewportEvent(QEvent *event) override
    {
        if (event->type() == QEvent::Enter)
            startFade(1.0, 120);
        else if (event->type() == QEvent::Leave)
            startFade(0.0, 400);
        return QHeaderView::viewportEvent(event);
    }

    void paintEvent(QPaintEvent *event) override
    {
        QHeaderView::paintEvent(event);
        if (count() == 0) return;

        // QHeaderView::paintEvent() (just called above) paints onto
        // viewport(), not onto this widget — QAbstractScrollArea puts a
        // separate viewport child on top of "this". Painting on "this"
        // instead lands underneath that child (invisible) and isn't a
        // valid paint device at this point in the cycle — the source of
        // the "QPainter::begin: Paint device returned engine == 0"
        // warnings. viewport() is also where viewportEvent() below
        // actually receives Enter/Leave, so it's the correct target
        // either way.
        QPainter p(viewport());

        int vpWidth  = viewport()->width();
        int vpHeight = viewport()->height();

        int used = length();
        if (used < vpWidth) {
            // 0,0,0,102 == rgba(0,0,0,0.4), matching "QHeaderView::section"
            // in PlaylistWidget's stylesheet below — keep both in sync.
            p.fillRect(QRect(used, 0, vpWidth - used, vpHeight), QColor(0, 0, 0, 102));
        }

        if (m_edgeOpacity <= 0.001) return;

        // Short, vertically-centered inset rather than full header height —
        // matches the subtler DeaDBeeF-style divider look rather than a
        // full-height rule.
        int inset = qRound(vpHeight * 0.2);
        int yTop  = inset;
        int yBot  = vpHeight - inset;

        p.setPen(QPen(QColor(160, 160, 160, int(180 * m_edgeOpacity)), 1));
        int x = 0;
        for (int i = 0; i < count(); ++i) {
            x += sectionSize(logicalIndex(i));
            p.drawLine(x - 1, yTop, x - 1, yBot);
        }
    }

private:
    void startFade(qreal target, int durationMs)
    {
        m_fadeAnim->stop();
        m_fadeAnim->setDuration(durationMs);
        m_fadeAnim->setStartValue(m_edgeOpacity);
        m_fadeAnim->setEndValue(target);
        m_fadeAnim->start();
    }

    qreal m_edgeOpacity = 0.0;
    QVariantAnimation *m_fadeAnim = nullptr;
};

PlaylistWidget::PlaylistWidget(QWidget *parent)
    : QTreeWidget(parent)
{
    // Must come before the header() calls below so they configure this
    // object rather than the default QHeaderView QTreeWidget starts with.
    setHeader(new PlaylistHeaderView(Qt::Horizontal, this));

    setRootIsDecorated(false);
    setSelectionBehavior(QAbstractItemView::SelectRows);
    setSelectionMode(QAbstractItemView::ExtendedSelection);
    setAlternatingRowColors(false);
    // Off, not true: with stretch on, the last column can never be dragged
    // shorter than "fills remaining viewport width." drawRow() below now
    // paints the selection/hover background into that gap itself, so this
    // no longer leaves a highlight that stops short of the right edge.
    header()->setStretchLastSection(false);
    header()->setSectionsMovable(false);

    // Accept drops from external sources (album buttons).
    // We handle all drop logic ourselves, so disable Qt's built-in DnD.
    setAcceptDrops(true);
    setDragEnabled(true);
    setDragDropMode(QAbstractItemView::DragDrop);
    setDropIndicatorShown(false); // we draw our own

    // Right-click on the column header → foobar2000-style checklist of
    // known columns, mirroring BrowserWidget's header menu pattern.
    header()->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(header(), &QHeaderView::customContextMenuRequested,
            this, [this](const QPoint &pos){
                QMenu menu(this);
                buildHeaderMenu(&menu);
                menu.exec(header()->mapToGlobal(pos));
            });

    connect(this, &QTreeWidget::itemDoubleClicked,
            this, [this](QTreeWidgetItem *item, int /*col*/) {
                auto it = m_itemToEntry.find(item);
                if (it == m_itemToEntry.end()) return;
                int entryIdx = it.value();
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
        "QRubberBand { "
        "  border: 1px solid rgba(255,255,255,0.8); "
        "  background: rgba(255,255,255,0.15); "
        "}"
        );

    connect(header(), &QHeaderView::sectionMoved,   this, &PlaylistWidget::saveHeaderState);
    connect(header(), &QHeaderView::sectionResized, this, &PlaylistWidget::saveHeaderState);

    applySettings();
}

// ---------------------------------------------------------------------------
void PlaylistWidget::applySettings()
{
    QSettings s("MusicPlayer", "musicplayer");

    int grpCount = s.beginReadArray("playlist/groupings");
    if (grpCount > 0) {
        s.setArrayIndex(0);
        m_groupingFormat = s.value("pattern", "%album% (%year%)").toString();
    } else {
        m_groupingFormat = "%album% (%year%)";
    }
    s.endArray();

    m_columns.clear();
    int colCount = s.beginReadArray("playlist/columns");
    if (colCount == 0) {
        s.endArray();
        m_columns = defaultColumns();
        // Nothing saved yet — this list (already including Playing) is what
        // eventually gets persisted, so mark migrated to avoid a redundant
        // migration on top of it later.
        s.setValue("playlist/isplayingColumnMigrated", true);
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
            // Missing key = saved before this feature existed, when it was
            // unconditionally shown — default to shown now.
            cd.enabled = s.value("enabled", true).toBool();
            m_columns.append(cd);
        }
        s.endArray();

        // One-time migration: columns saved before this feature existed
        // won't have it. Flag-gated, not presence-gated — so deliberately
        // removing it later via Settings sticks instead of reappearing.
        if (!s.value("playlist/isplayingColumnMigrated", false).toBool()) {
            m_columns.prepend(kPlayingColumn);
            saveColumnsToSettings();
        }
    }

    rebuild();
}

// ---------------------------------------------------------------------------
void PlaylistWidget::setEntries(const QList<PlaylistEntry> &entries)
{
    m_currentEntryIndex = -1;   // full replace — nothing new corresponds to whatever was playing before
    m_entries = entries;
    rebuild();
    emit entriesChanged();
}

// ---------------------------------------------------------------------------
// Insert `entries` so the first new entry lands at track index `atTrackIndex`.
// Pass -1 (or any value >= m_entries.size()) to append.
void PlaylistWidget::insertEntries(const QList<PlaylistEntry> &entries, int atTrackIndex)
{
    if (entries.isEmpty()) return;

    bool append   = (atTrackIndex < 0 || atTrackIndex >= m_entries.size());
    int insertPos = append ? m_entries.size() : atTrackIndex;

    if (append)
        m_entries.append(entries);
    else
        for (int i = entries.size() - 1; i >= 0; --i)
            m_entries.insert(atTrackIndex, entries[i]);

    if (m_currentEntryIndex >= insertPos)
        m_currentEntryIndex += entries.size();

    rebuild();
    emit entriesChanged();
}

// ---------------------------------------------------------------------------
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
    int previousEntryIndex = m_currentEntryIndex;

    QTreeWidgetItem *targetItem = (gstIndex >= 0 && gstIndex < m_entryToItem.size())
                                      ? m_entryToItem[gstIndex] : nullptr;
    m_currentEntryIndex = targetItem ? gstIndex : -1;

    // Refresh just the two rows whose Playing glyph actually changed,
    // rather than a full rebuild() on every track change.
    if (previousEntryIndex != m_currentEntryIndex) {
        if (previousEntryIndex  >= 0) refreshRow(previousEntryIndex);
        if (m_currentEntryIndex >= 0) refreshRow(m_currentEntryIndex);
    }

    if (!targetItem) return;   // not in the playlist — nothing to select/scroll to either

    applyCurrentEntrySelection();
    scrollToItem(targetItem);
}

// Re-applies m_currentEntryIndex's current/selection state to whichever
// QTreeWidgetItem now represents that entry. Shared by setCurrentRow()
// (a new track started) and rebuild() (every item was just destroyed and
// recreated — clear() drops Qt's own currentItem() with nothing restoring
// it, which was the actual cause of the ReplayGain/volume reset above).
//
// Deliberately not setCurrentItem() — it selects without clearing, which
// is the accumulating-selection bug fixed a couple of rounds back.
// selectionModel() gives independent control: current always moves
// (MainWindow needs it for now-playing art/ReplayGain regardless of this
// setting), selection only moves when the setting says so, and replaces
// rather than adds when it does.
void PlaylistWidget::applyCurrentEntrySelection()
{
    if (m_currentEntryIndex < 0 || m_currentEntryIndex >= m_entryToItem.size()) return;

    QTreeWidgetItem *item = m_entryToItem[m_currentEntryIndex];
    if (!item) return;

    QModelIndex idx = indexFromItem(item);
    QSettings s("MusicPlayer", "musicplayer");
    if (s.value("playlist/selectionFollowsPlayback", true).toBool())
        selectionModel()->setCurrentIndex(idx, QItemSelectionModel::ClearAndSelect | QItemSelectionModel::Rows);
    else
        selectionModel()->setCurrentIndex(idx, QItemSelectionModel::NoUpdate);
}

void PlaylistWidget::keyPressEvent(QKeyEvent *event)
{
    if (event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter) {
        QTreeWidgetItem *item = currentItem();
        if (item) {
            auto it = m_itemToEntry.constFind(item);
            if (it != m_itemToEntry.constEnd()) {
                emit trackDoubleClicked(m_entries[it.value()].filePath, it.value());
                return;
            }
        }
    }
    QTreeWidget::keyPressEvent(event);
}

// Returns {selectedTrackCount, totalDurationMs} for the current selection.
QPair<int, qint64> PlaylistWidget::selectionStats() const
{
    int count = 0;
    qint64 totalMs = 0;
    for (QTreeWidgetItem *item : selectedItems()) {
        auto it = m_itemToEntry.constFind(item);
        if (it != m_itemToEntry.constEnd()) {
            ++count;
            totalMs += m_entries[it.value()].durationMs;
        }
    }
    return {count, totalMs};
}

// ---------------------------------------------------------------------------
void PlaylistWidget::rebuild()
{
    setUpdatesEnabled(false);
    clear();
    m_itemToEntry.clear();
    m_entryToItem.fill(nullptr, m_entries.size());
    // fprintf(stderr, "clear took %lld ms\n", timer.elapsed()); timer.restart();

    // m_columns holds every defined column, shown or hidden — only the
    // enabled ones get a header/section here and in the row-fill loop below.
    const QList<ColumnDef> cols = visibleColumns();

    setColumnCount(cols.size());
    QStringList headers;
    for (const ColumnDef &cd : cols)
        headers << cd.name;
    setHeaderLabels(headers);

    for (int i = 0; i < cols.size(); ++i)
        header()->setSectionResizeMode(i, QHeaderView::Interactive);

    QSettings s("MusicPlayer", "musicplayer");
    QByteArray state = s.value("playlist/headerState").toByteArray();
    if (!state.isEmpty())
        header()->restoreState(state);

    // restoreState() above re-applies whatever stretchLastSection value was
    // baked into the saved blob — true, from every session before this
    // feature existed. Re-assert false every rebuild(), not just once in
    // the constructor, or old saved header state silently undoes this on
    // the very first rebuild() after startup.
    header()->setStretchLastSection(false);

    header()->setSectionsMovable(true);

    if (m_entries.isEmpty()) { setUpdatesEnabled(true); return; }

    QString lastGroup;
    for (int i = 0; i < m_entries.size(); ++i) {
        const PlaylistEntry &e = m_entries[i];
        QString group = resolveFormat(m_groupingFormat, e, i);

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
        for (int col = 0; col < cols.size(); ++col) {
            QString text = resolveFormat(cols[col].pattern, e, i);
            row->setText(col, text);
            row->setTextAlignment(col, cols[col].alignment | Qt::AlignVCenter);
        }
        m_itemToEntry[row] = i;
        m_entryToItem[i]   = row;
    }

    // fprintf(stderr, "building items took %lld ms\n", timer.elapsed()); timer.restart();
    expandAll();
    // fprintf(stderr, "expandAll took %lld ms\n", timer.elapsed()); timer.restart();

    // Deliberately not scrolling here, unlike setCurrentRow() — a
    // settings/reorder-triggered rebuild shouldn't yank the viewport just
    // because it's re-marking the already-visible playing row as current.
    applyCurrentEntrySelection();

    setUpdatesEnabled(true);
    // fprintf(stderr, "setUpdatesEnabled took %lld ms\n", timer.elapsed());
}

QString PlaylistWidget::resolveFormat(const QString &fmt, const PlaylistEntry &e, int entryIndex) const
{
    TitleFormatTrack t = TitleFormatTrack::fromEntry(e);
    // isplaying is runtime playback state, not something a PlaylistEntry
    // carries — inject it here so it's a real field the parser can use in
    // %isplaying% and $if(%isplaying%,...) anywhere, not a column-only
    // special case. entryIndex >= 0 guard matters specifically when
    // nothing's playing (m_currentEntryIndex == -1): a caller that didn't
    // pass an index shouldn't accidentally match that.
    t.fields["isplaying"] = (entryIndex >= 0 && entryIndex == m_currentEntryIndex)
                                ? QStringLiteral("1") : QString();
    return TitleFormatter::evaluate(fmt, t);
}
void PlaylistWidget::buildCopyMenu(QMenu &parentMenu, const QList<int> &indices)
{
    QMenu *copyMenu = parentMenu.addMenu("Copy");
    QSettings s("MusicPlayer", "musicplayer");

    // Splits a newline-separated %token% list into keys, trimmed, with
    // optional surrounding '%' stripped ("title" and "%title%" both work).
    // Case is preserved — extraTags lookups are presumably case-sensitive —
    // comparisons below lowercase as needed instead.
    auto parseTokenList = [](const QString &raw) {
        QStringList keys;
        for (QString line : raw.split('\n', Qt::SkipEmptyParts)) {
            line = line.trimmed();
            if (line.startsWith('%')) line = line.mid(1);
            if (line.endsWith('%'))   line.chop(1);
            if (!line.isEmpty())
                keys << line;
        }
        return keys;
    };

    // A couple of known compound tokens get a nicer label; everything else
    // just gets its first letter capitalised.
    auto prettifyLabel = [](const QString &key) {
        static const QHash<QString, QString> kKnownLabels = {
                                                             { "albumartist", "Album Artist" },
                                                             { "playcount",   "Play Count"   },
                                                             };
        auto it = kKnownLabels.constFind(key.toLower());
        if (it != kKnownLabels.constEnd()) return it.value();
        return key.isEmpty() ? key : key.left(1).toUpper() + key.mid(1);
    };

    auto addCopyAction = [this, copyMenu, indices, prettifyLabel](const QString &key) {
        QString token = "%" + key + "%";
        QAction *act = copyMenu->addAction(prettifyLabel(key));
        connect(act, &QAction::triggered, this, [this, indices, token] {
            QStringList lines;
            for (int idx : indices)
                lines << resolveFormat(token, m_entries[idx], idx);
            QGuiApplication::clipboard()->setText(lines.join('\n'));
        });
    };

    // Must match loadSettings()'s fallback in settingsWindow.cpp.
    QString defaultCoreFields =
        "%title%\n"
        "%artist%\n"
        "%album%\n"
        "%albumartist%\n"
        "%track%\n"
        "%disc%\n"
        "%duration%\n"
        "%year%\n"
        "%genre%";
    QStringList coreKeys = parseTokenList(
        s.value("playlist/copyMenuCoreFields", defaultCoreFields).toString());

    QSet<QString> usedKeysLower;
    for (const QString &key : coreKeys) {
        QString lower = key.toLower();
        if (usedKeysLower.contains(lower)) continue;   // settings text had the same field twice
        usedKeysLower.insert(lower);   // reserved either way, so it can't also show up below

        QString token = "%" + key + "%";
        bool presentOnAnySelected = false;
        for (int idx : indices) {
            if (!resolveFormat(token, m_entries[idx], idx).isEmpty()) { presentOnAnySelected = true; break; }
        }
        if (!presentOnAnySelected) continue;   // e.g. %genre% on an untagged file — don't offer to copy nothing

        addCopyAction(key);
    }

    if (!s.value("playlist/copyMenuShowAllTags", true).toBool())
        return;

    QSet<QString> ignoredKeysLower;
    for (const QString &key : parseTokenList(s.value("playlist/copyMenuIgnoredTags", "").toString()))
        ignoredKeysLower.insert(key.toLower());

    // Union of extraTags across the selection, minus anything already shown
    // above or explicitly ignored. Original tag casing is kept for the
    // actual copy token; only the exclusion check is case-insensitive.
    QSet<QString> extraKeySet;
    for (int idx : indices)
        for (auto it = m_entries[idx].extraTags.constBegin(); it != m_entries[idx].extraTags.constEnd(); ++it) {
            QString lower = it.key().toLower();
            if (!usedKeysLower.contains(lower) && !ignoredKeysLower.contains(lower))
                extraKeySet.insert(it.key());
        }

    if (!extraKeySet.isEmpty()) {
        QStringList extraKeys;
        for (const QString &key : extraKeySet)
            extraKeys << key;
        std::sort(extraKeys.begin(), extraKeys.end(), [](const QString &a, const QString &b) {
            return a.compare(b, Qt::CaseInsensitive) < 0;
        });

        copyMenu->addSeparator();
        for (const QString &key : extraKeys)
            addCopyAction(key);
    }
}

void PlaylistWidget::contextMenuEvent(QContextMenuEvent *event)
{
    QMenu menu(this);

    // Collect selected track indices — skip group-header rows
    QList<int> selectedIndices;
    for (QTreeWidgetItem *item : selectedItems()) {
        auto it = m_itemToEntry.constFind(item);
        if (it != m_itemToEntry.constEnd())
            selectedIndices << it.value();
    }

    if (!selectedIndices.isEmpty()) {
        QMenu *tagsMenu = menu.addMenu("Tags");

        QStringList editPaths;
        for (int idx : selectedIndices)
            editPaths << m_entries[idx].filePath;

        QString editLabel = selectedIndices.size() == 1
                                ? "Edit…"
                                : QString("Edit %1 tracks…").arg(selectedIndices.size());
        QAction *editAct = tagsMenu->addAction(editLabel);
        connect(editAct, &QAction::triggered, this, [this, editPaths]{
            emit editTagsRequested(editPaths);
        });
        tagsMenu->addSeparator();

        buildCopyMenu(*tagsMenu, selectedIndices);

        menu.addSeparator();

        QString label = selectedIndices.size() == 1
                            ? "Remove track"
                            : QString("Remove %1 tracks").arg(selectedIndices.size());
        QAction *removeAct = menu.addAction(label);
        connect(removeAct, &QAction::triggered, this, &PlaylistWidget::removeSelected);
        menu.addSeparator();
    }

    QAction *settingsAct = menu.addAction("Playlist Settings…");
    connect(settingsAct, &QAction::triggered, this, &PlaylistWidget::settingsRequested);
    menu.exec(event->globalPos());
}
void PlaylistWidget::updateEntryTags(int index, QHash<QString,QString> tags)
{
    if (index < 0 || index >= m_entries.size()) return;
    m_entries[index].extraTags = tags;

    bool groupingUsesExtraTag = false;
    for (const QString &key : tags.keys()) {
        if (m_groupingFormat.contains("%" + key + "%")) {
            groupingUsesExtraTag = true;
            break;
        }
    }
    if (groupingUsesExtraTag) {
        if (!m_rebuildPending) {
            m_rebuildPending = true;
            QMetaObject::invokeMethod(this, [this]{
                m_rebuildPending = false;
                rebuild();
            }, Qt::QueuedConnection);
        }
    } else {
        refreshRow(index);
    }
}

// ---------------------------------------------------------------------------
// Called after TagEditorDialog saves — updates extraTags AND the mirrored
// structured fields (title/artist/album/genre/track/disc) so the row is
// correct regardless of which one TitleFormatTrack::fromEntry prioritises.
void PlaylistWidget::applyTagEdit(const QString &filePath, const QHash<QString, QString> &tags)
{
    bool groupingAffected = false;
    QList<int> touched;

    for (int i = 0; i < m_entries.size(); ++i) {
        if (m_entries[i].filePath != filePath) continue;

        PlaylistEntry &e = m_entries[i];
        e.extraTags = tags;

        if (tags.contains("title"))       e.title  = tags.value("title");
        if (tags.contains("album"))       e.album  = tags.value("album");
        if (tags.contains("genre"))       e.genre  = tags.value("genre");
        if (tags.contains("albumartist")) e.artist = tags.value("albumartist");
        else if (tags.contains("artist")) e.artist = tags.value("artist");
        if (tags.contains("tracknumber")) e.trackNumber = tags.value("tracknumber").section('/', 0, 0).toInt();
        if (tags.contains("discnumber"))  e.discNumber  = tags.value("discnumber").section('/', 0, 0).toInt();

        for (auto it = tags.constBegin(); it != tags.constEnd(); ++it)
            if (m_groupingFormat.contains("%" + it.key() + "%"))
                groupingAffected = true;

        touched << i;
    }

    if (touched.isEmpty()) return;

    if (groupingAffected)
        rebuild();
    else
        for (int i : touched) refreshRow(i);
}

void PlaylistWidget::refreshRow(int entryIndex)
{
    if (entryIndex < 0 || entryIndex >= m_entryToItem.size()) return;
    QTreeWidgetItem *row = m_entryToItem[entryIndex];
    if (!row) return;

    // Re-filtered on every call rather than cached: this fires once per tag
    // update / track change, not per frame, so filtering ~10 entries isn't
    // worth guarding against without profiling it first.
    const QList<ColumnDef> cols = visibleColumns();
    const PlaylistEntry &e = m_entries[entryIndex];
    for (int col = 0; col < cols.size(); ++col)
        row->setText(col, resolveFormat(cols[col].pattern, e, entryIndex));
}

void PlaylistWidget::saveHeaderState()
{
    QSettings s("MusicPlayer", "musicplayer");
    s.setValue("playlist/headerState", header()->saveState());
}

// ---------------------------------------------------------------------------
// Column header menu
// ---------------------------------------------------------------------------
// The one and only column list — every column that exists, shown or hidden.
// SettingsWindow's table (Add/Remove/edit) and this default set are the only
// two places columns get defined; there's no separate "standard" catalog.
QList<ColumnDef> PlaylistWidget::defaultColumns()
{
    return {
            { "Playing",      "$if(%isplaying%,⏵,)", Qt::AlignCenter, true  },
            { "Track#",       "%track%",             Qt::AlignCenter, true  },
            { "Title",        "%title%",             Qt::AlignLeft,   true  },
            { "Artist",       "%artist%",            Qt::AlignLeft,   true  },
            { "Album",        "%album%",             Qt::AlignLeft,   true  },
            { "Duration",     "%duration%",          Qt::AlignLeft,   true  },
            { "Album Artist", "%albumartist%",       Qt::AlignLeft,   false },
            { "Genre",        "%genre%",             Qt::AlignLeft,   false },
            { "Year",         "%year%",              Qt::AlignCenter, false },
            { "Disc#",        "%disc%",              Qt::AlignCenter, false },
            };
}

QList<ColumnDef> PlaylistWidget::visibleColumns() const
{
    QList<ColumnDef> out;
    for (const ColumnDef &c : m_columns)
        if (c.enabled) out << c;
    return out;
}

void PlaylistWidget::buildHeaderMenu(QMenu *menu)
{
    for (int i = 0; i < m_columns.size(); ++i) {
        auto *act = menu->addAction(m_columns[i].name);
        act->setCheckable(true);
        act->setChecked(m_columns[i].enabled);
        connect(act, &QAction::triggered, this, [this, i]{ toggleColumnEnabled(i); });
    }

    menu->addSeparator();
    QAction *editAct = menu->addAction("Columns…");
    connect(editAct, &QAction::triggered, this, &PlaylistWidget::settingsRequested);
}

void PlaylistWidget::toggleColumnEnabled(int index)
{
    if (index < 0 || index >= m_columns.size()) return;

    int enabledCount = 0;
    for (const ColumnDef &c : m_columns) if (c.enabled) ++enabledCount;
    if (m_columns[index].enabled && enabledCount == 1) return;   // keep at least one visible

    m_columns[index].enabled = !m_columns[index].enabled;
    saveColumnsToSettings();
    rebuild();
}

void PlaylistWidget::saveColumnsToSettings()
{
    QSettings s("MusicPlayer", "musicplayer");
    s.beginWriteArray("playlist/columns");
    for (int i = 0; i < m_columns.size(); ++i) {
        s.setArrayIndex(i);
        s.setValue("name",    m_columns[i].name);
        s.setValue("pattern", m_columns[i].pattern);
        s.setValue("alignment",
                   m_columns[i].alignment == Qt::AlignCenter ? "Center" :
                       m_columns[i].alignment == Qt::AlignRight  ? "Right"  : "Left");
        s.setValue("enabled", m_columns[i].enabled);
    }
    s.endArray();
    s.setValue("playlist/isplayingColumnMigrated", true);
}

// ---------------------------------------------------------------------------
void PlaylistWidget::drawRow(QPainter *painter, const QStyleOptionViewItem &option,
                             const QModelIndex &index) const
{
    QTreeWidget::drawRow(painter, option, index);

    QTreeWidgetItem *item = itemFromIndex(index);
    if (item && item->isFirstColumnSpanned())
        return;   // group-header rows already span the full row width

    int used    = header()->length();
    int vpWidth = viewport()->width();
    if (used >= vpWidth) return;

    QRect extra(used, option.rect.top(), vpWidth - used, option.rect.height());
    if (option.state & QStyle::State_Selected)
        painter->fillRect(extra, QColor(255, 255, 255, 38));   // matches ::item:selected
    else if (option.state & QStyle::State_MouseOver)
        painter->fillRect(extra, QColor(255, 255, 255, 18));   // matches ::item:hover:!selected
}

// ---------------------------------------------------------------------------
// Drag & drop — accepting album drags from the album grid
// ---------------------------------------------------------------------------

void PlaylistWidget::dragEnterEvent(QDragEnterEvent *event)
{
    if (event->mimeData()->hasFormat(kAlbumMime) || event->mimeData()->hasFormat(kAlbumsMime)
        || event->mimeData()->hasFormat(kInternalMime)
        || hasDroppableFiles(event->mimeData())) {
        event->acceptProposedAction();
        m_dropIndicatorIndex = dropTrackIndex(event->pos());
        viewport()->update();
    } else {
        QTreeWidget::dragEnterEvent(event);
    }
}

void PlaylistWidget::dragMoveEvent(QDragMoveEvent *event)
{
    if (event->mimeData()->hasFormat(kAlbumMime) || event->mimeData()->hasFormat(kAlbumsMime)
        || event->mimeData()->hasFormat(kInternalMime)
        || hasDroppableFiles(event->mimeData())) {
        event->acceptProposedAction();
        int idx = dropTrackIndex(event->pos());
        if (idx != m_dropIndicatorIndex) {
            m_dropIndicatorIndex = idx;
            viewport()->update();
        }
    } else {
        QTreeWidget::dragMoveEvent(event);
    }
}

void PlaylistWidget::dragLeaveEvent(QDragLeaveEvent *event)
{
    m_dropIndicatorIndex = -1;
    viewport()->update();
    QTreeWidget::dragLeaveEvent(event);
}

void PlaylistWidget::dropEvent(QDropEvent *event)
{
    if (event->mimeData()->hasFormat(kInternalMime)) {
        m_dropIndicatorIndex = -1;
        viewport()->update();

        QByteArray data = event->mimeData()->data(kInternalMime);
        QDataStream stream(data);
        QList<int> indices;
        stream >> indices;

        int trackIdx = dropTrackIndex(event->pos());
        event->acceptProposedAction();

        moveEntries(indices, trackIdx);
        return;
    }

    if (event->mimeData()->hasFormat(kAlbumsMime)) {
        m_dropIndicatorIndex = -1;
        viewport()->update();

        QByteArray data = event->mimeData()->data(kAlbumsMime);
        QDataStream stream(data);
        QList<int> albumIds;
        stream >> albumIds;

        int trackIdx = dropTrackIndex(event->pos());
        event->acceptProposedAction();

        emit albumsDroppedAt(albumIds, trackIdx);
        return;
    }

    if (event->mimeData()->hasUrls()) {
        m_dropIndicatorIndex = -1;
        viewport()->update();

        const QStringList paths = audioPathsFromMime(event->mimeData());
        if (paths.isEmpty()) { event->ignore(); return; }

        int trackIdx = dropTrackIndex(event->pos());
        // CopyAction on purpose: accepting a proposed Move can make the
        // file manager delete the source file afterwards.
        event->setDropAction(Qt::CopyAction);
        event->accept();

        emit filesDroppedAt(paths, trackIdx);
        return;
    }

    if (!event->mimeData()->hasFormat(kAlbumMime)) {
        QTreeWidget::dropEvent(event);
        return;
    }

    m_dropIndicatorIndex = -1;
    viewport()->update();

    bool ok = false;
    int albumId = event->mimeData()->data(kAlbumMime).toInt(&ok);
    if (!ok) { event->ignore(); return; }

    int trackIdx = dropTrackIndex(event->pos());
    event->acceptProposedAction();

    emit albumDroppedAt(albumId, trackIdx);
}

// ---------------------------------------------------------------------------
// Returns the track-entry index (0 … m_entries.size()) at which a drop at
// viewport position `pos` should insert. We find the item under the cursor
// and, depending on whether the cursor is in the top or bottom half of the
// row, insert before or after that item's track index.
int PlaylistWidget::dropTrackIndex(const QPoint &pos) const
{
    if (m_entries.isEmpty()) return 0;

    QTreeWidgetItem *item = itemAt(pos);
    if (!item) {
        // Below all items → append
        return m_entries.size();
    }

    // Is it a group-header row (not in m_itemToEntry)?
    auto it = m_itemToEntry.constFind(item);
    if (it == m_itemToEntry.constEnd()) {
        // It's a header. Insert before the first track that follows this header.
        // Walk downwards until we find a track item.
        int topIdx = indexOfTopLevelItem(item);
        for (int i = topIdx + 1; i < topLevelItemCount(); ++i) {
            QTreeWidgetItem *candidate = topLevelItem(i);
            auto cit = m_itemToEntry.constFind(candidate);
            if (cit != m_itemToEntry.constEnd())
                return cit.value();
        }
        return m_entries.size();
    }

    int trackIdx = it.value();
    QRect rect   = visualItemRect(item);
    // Bottom half of the row → insert after this track
    if (pos.y() >= rect.top() + rect.height() / 2)
        return trackIdx + 1;
    return trackIdx;
}
// ---------------------------------------------------------------------------
// Internal reorder — drag rows to a new position within the playlist
// ---------------------------------------------------------------------------
void PlaylistWidget::startDrag(Qt::DropActions /*supportedActions*/)
{
    QList<int> indices;
    for (QTreeWidgetItem *item : selectedItems()) {
        auto it = m_itemToEntry.constFind(item);
        if (it != m_itemToEntry.constEnd())
            indices << it.value();
    }
    if (indices.isEmpty()) return;
    std::sort(indices.begin(), indices.end());

    QByteArray data;
    QDataStream stream(&data, QIODevice::WriteOnly);
    stream << indices;

    auto *mime = new QMimeData;
    mime->setData(kInternalMime, data);

    auto *drag = new QDrag(this);
    drag->setMimeData(mime);
    drag->exec(Qt::MoveAction);
}

// Maps an entry's index from before a moveEntries() reorder to where it
// lands after — either it's part of the dragged block (lands at the same
// offset within the block), or it isn't (shifts by how many moved rows
// crossed over it). Used to keep m_currentEntryIndex on the right row
// whether or not the playing track is itself part of the drag.
static int remapIndexAfterMove(int origIdx, const QList<int> &sortedIndices,
                               int adjustedTarget, int movedCount)
{
    if (origIdx < 0) return -1;

    int rank = sortedIndices.indexOf(origIdx);
    if (rank >= 0)
        return adjustedTarget + rank;

    int removedBefore = 0;
    for (int idx : sortedIndices)
        if (idx < origIdx) ++removedBefore;
    int postRemoval = origIdx - removedBefore;
    return postRemoval + (postRemoval >= adjustedTarget ? movedCount : 0);
}

void PlaylistWidget::moveEntries(QList<int> indices, int targetIdx)
{
    if (indices.isEmpty()) return;
    std::sort(indices.begin(), indices.end());

    int playingOrig = m_currentEntryIndex;

    QList<PlaylistEntry> moving;
    for (int idx : indices)
        moving << m_entries[idx];

    // Account for the fact that removing earlier items shifts targetIdx left
    int adjustedTarget = targetIdx;
    for (int idx : indices)
        if (idx < targetIdx) --adjustedTarget;

    for (int i = indices.size() - 1; i >= 0; --i)
        m_entries.removeAt(indices[i]);

    adjustedTarget = qBound(0, adjustedTarget, m_entries.size());

    for (int i = moving.size() - 1; i >= 0; --i)
        m_entries.insert(adjustedTarget, moving[i]);

    m_currentEntryIndex = remapIndexAfterMove(playingOrig, indices, adjustedTarget, moving.size());

    rebuild();
    emit entriesChanged();

    // Re-select the moved block at its new location
    clearSelection();
    for (auto it = m_itemToEntry.constBegin(); it != m_itemToEntry.constEnd(); ++it)
        if (it.value() >= adjustedTarget && it.value() < adjustedTarget + moving.size())
            it.key()->setSelected(true);
}
// ---------------------------------------------------------------------------
// Custom drop-indicator line drawn over the viewport
void PlaylistWidget::paintEvent(QPaintEvent *event)
{
    QTreeWidget::paintEvent(event);

    if (m_dropIndicatorIndex < 0) return;

    // Find the y coordinate for the indicator line.
    // If index == 0 → top of the first item.
    // If index == m_entries.size() → bottom of the last item.
    int y = -1;

    if (m_entries.isEmpty()) {
        y = 0;
    } else if (m_dropIndicatorIndex >= m_entries.size()) {
        // Find the last track item
        for (auto it = m_itemToEntry.cbegin(); it != m_itemToEntry.cend(); ++it) {
            if (it.value() == m_entries.size() - 1) {
                QRect r = visualItemRect(it.key());
                y = r.bottom();
                break;
            }
        }
    } else {
        // Find the item whose track index == m_dropIndicatorIndex
        for (auto it = m_itemToEntry.cbegin(); it != m_itemToEntry.cend(); ++it) {
            if (it.value() == m_dropIndicatorIndex) {
                y = visualItemRect(it.key()).top();
                break;
            }
        }
    }

    if (y < 0) return;

    QPainter p(viewport());
    p.setPen(QPen(QColor(255, 255, 255, 180), 2));
    p.drawLine(0, y, viewport()->width(), y);

    // Small triangular nubs at each end
    const int nub = 5;
    p.setBrush(QColor(255, 255, 255, 180));
    p.setPen(Qt::NoPen);
    QPoint leftTri[3]  = { {0, y - nub}, {nub, y}, {0, y + nub} };
    QPoint rightTri[3] = { {viewport()->width(), y - nub},
                          {viewport()->width() - nub, y},
                          {viewport()->width(), y + nub} };
    p.drawPolygon(leftTri, 3);
    p.drawPolygon(rightTri, 3);
}
void PlaylistWidget::invertSelection()
{
    for (auto it = m_itemToEntry.constBegin(); it != m_itemToEntry.constEnd(); ++it)
        it.key()->setSelected(!it.key()->isSelected());
}

void PlaylistWidget::removeSelected()
{
    QList<int> indices;
    for (QTreeWidgetItem *item : selectedItems()) {
        auto it = m_itemToEntry.constFind(item);
        if (it != m_itemToEntry.constEnd())
            indices << it.value();
    }
    if (indices.isEmpty()) return;

    std::sort(indices.begin(), indices.end(), std::greater<int>());

    if (m_currentEntryIndex >= 0) {
        if (indices.contains(m_currentEntryIndex)) {
            m_currentEntryIndex = -1;   // the playing row itself got removed
        } else {
            int removedBefore = 0;
            for (int idx : indices)
                if (idx < m_currentEntryIndex) ++removedBefore;
            m_currentEntryIndex -= removedBefore;
        }
    }

    for (int idx : indices)
        m_entries.removeAt(idx);
    rebuild();
    emit entriesChanged();
}
