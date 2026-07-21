#include "tagEditorDialog.h"
#include "tagValueEditDialog.h"

#include <taglib/fileref.h>
#include <taglib/tpropertymap.h>

#include <QTableWidget>
#include <QTableWidgetItem>
#include <QHeaderView>
#include <QItemSelectionModel>
#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QDialogButtonBox>
#include <QPushButton>
#include <QMessageBox>
#include <QSettings>
#include <QLabel>
#include <QFileInfo>
#include <QColor>
#include <QSet>
#include <algorithm>

static QStringList parseTokenList(const QString &raw)
{
    QStringList keys;
    for (QString line : raw.split('\n', Qt::SkipEmptyParts)) {
        line = line.trimmed();
        if (line.startsWith('%')) line = line.mid(1);
        if (line.endsWith('%'))   line.chop(1);
        if (!line.isEmpty())
            keys << line;
    }
    return keys;
}

static QString coreTokenToPropertyKey(const QString &token, const QStringList &availableKeys)
{
    QString t = token.toLower();
    if (t == "title")       return "TITLE";
    if (t == "artist")      return "ARTIST";
    if (t == "album")       return "ALBUM";
    if (t == "albumartist") return "ALBUMARTIST";
    if (t == "track")       return "TRACKNUMBER";
    if (t == "disc")        return "DISCNUMBER";
    if (t == "genre")       return "GENRE";
    if (t == "year") {
        if (availableKeys.contains("DATE"))         return "DATE";
        if (availableKeys.contains("ORIGINALDATE")) return "ORIGINALDATE";
    }
    return {};
}

static const QColor kKeepPlaceholderColor(140, 140, 140);

// Value item Qt::UserRole — what kind of row this is, and therefore what
// saving/double-click/editing should do with it.
static constexpr int kNormalValue         = 0;   // real, editable value
static constexpr int kKeepPlaceholder     = 1;   // "<keep>" — differs across files, leave alone
static constexpr int kUnsupportedReadOnly = 2;   // TagLib can see it exists but can't expose it as text

TagEditorDialog::TagEditorDialog(const QStringList &filePaths, QWidget *parent)
    : QDialog(parent), m_filePaths(filePaths)
{
    QString titleText = filePaths.size() == 1
                            ? QFileInfo(filePaths.first()).fileName()
                            : QString("%1 tracks").arg(filePaths.size());
    setWindowTitle("Edit Tags — " + titleText);
    resize(480, 520);

    auto *layout = new QVBoxLayout(this);

    QString pathText = filePaths.size() == 1
                           ? filePaths.first()
                           : QString("%1 files selected").arg(filePaths.size());
    auto *pathLabel = new QLabel(pathText, this);
    pathLabel->setWordWrap(true);
    pathLabel->setStyleSheet("color: #888;");
    layout->addWidget(pathLabel);

    m_table = new QTableWidget(this);
    m_table->setColumnCount(2);
    m_table->setHorizontalHeaderLabels({"Tag", "Value"});
    m_table->horizontalHeader()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
    m_table->horizontalHeader()->setSectionResizeMode(1, QHeaderView::Stretch);
    m_table->verticalHeader()->setVisible(false);
    m_table->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_table->setSelectionMode(QAbstractItemView::ExtendedSelection);
    m_table->setEditTriggers(QAbstractItemView::EditKeyPressed | QAbstractItemView::AnyKeyPressed);
    layout->addWidget(m_table, 1);

    connect(m_table, &QTableWidget::itemChanged, this, &TagEditorDialog::onTagValueItemChanged);

    connect(m_table, &QTableWidget::cellDoubleClicked, this, [this](int row, int column){
        if (column != 1) return;
        QTableWidgetItem *item = m_table->item(row, 1);
        int kind = item->data(Qt::UserRole).toInt();
        if (kind == kUnsupportedReadOnly) return;   // nothing to show — see its tooltip

        QString key     = m_table->item(row, 0)->text();
        QString initial = (kind == kKeepPlaceholder) ? QString() : item->text();

        TagValueEditDialog dlg(key, initial, this);
        if (dlg.exec() != QDialog::Accepted) return;

        item->setText(dlg.value());
        item->setData(Qt::UserRole, kNormalValue);
        item->setData(Qt::ForegroundRole, QVariant());
    });

    auto *bottomRow = new QHBoxLayout();

    auto *addButton = new QPushButton("Add New", this);
    connect(addButton, &QPushButton::clicked, this, &TagEditorDialog::onAddNewTag);
    bottomRow->addWidget(addButton);

    m_removeButton = new QPushButton("Remove", this);
    m_removeButton->setEnabled(false);
    connect(m_removeButton, &QPushButton::clicked, this, &TagEditorDialog::onRemoveSelectedTags);
    bottomRow->addWidget(m_removeButton);

    connect(m_table, &QTableWidget::itemSelectionChanged, this, [this]{
        m_removeButton->setEnabled(!m_table->selectionModel()->selectedRows().isEmpty());
    });

    bottomRow->addStretch(1);

    auto *buttons = new QDialogButtonBox(
        QDialogButtonBox::Ok | QDialogButtonBox::Apply | QDialogButtonBox::Cancel, this);
    connect(buttons, &QDialogButtonBox::accepted, this, &TagEditorDialog::onOk);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    connect(buttons->button(QDialogButtonBox::Apply), &QPushButton::clicked,
            this, &TagEditorDialog::onApply);
    bottomRow->addWidget(buttons);

    layout->addLayout(bottomRow);

    m_valid = loadTags();
}

// ---------------------------------------------------------------------------
bool TagEditorDialog::loadTags()
{
    QList<TagLib::PropertyMap> perFileProps;
    QStringList failedFiles;

    for (const QString &path : m_filePaths) {
        TagLib::FileRef ref(path.toUtf8().constData());
        if (ref.isNull() || !ref.file()) {
            failedFiles << path;
            continue;
        }
        perFileProps << ref.file()->properties();
    }

    if (perFileProps.isEmpty()) {
        QMessageBox::warning(this, "Edit Tags", "Could not read tags from the selected file(s).");
        return false;
    }
    if (!failedFiles.isEmpty()) {
        QMessageBox::warning(this, "Edit Tags",
                             "Could not read " + QString::number(failedFiles.size())
                                 + " of the selected files — continuing with the rest.");
    }

    QSet<QString> allKeysSet;
    for (const TagLib::PropertyMap &props : perFileProps)
        for (auto it = props.begin(); it != props.end(); ++it)
            allKeysSet.insert(QString::fromStdString(it->first.to8Bit(true)));

    QStringList allKeys;
    for (const QString &k : allKeysSet) allKeys << k;

    QHash<QString, QString> commonValue;
    QSet<QString> conflicted;

    for (const QString &key : allKeys) {
        TagLib::String tkey(key.toUtf8().constData(), TagLib::String::UTF8);
        bool first = true;
        QString sharedValue;
        bool conflict = false;

        for (const TagLib::PropertyMap &props : perFileProps) {
            TagLib::StringList values = props.value(tkey);
            QString v = values.isEmpty() ? QString()
                                         : QString::fromStdString(values.front().to8Bit(true));
            if (first) { sharedValue = v; first = false; }
            else if (v != sharedValue) { conflict = true; break; }
        }

        if (conflict) conflicted.insert(key);
        else          commonValue[key] = sharedValue;
    }

    // Frames TagLib knows exist but can't expose as plain text (an ID3v2
    // POPM/rating, PRIV, etc.) land in unsupportedData() instead of
    // properties() — invisible to everything above. Surface them as
    // read-only rows instead of silently dropping them. Embedded art
    // (APIC / MP4 covr) is deliberately excluded — not really a "tag"
    // here, and it'd otherwise show up on almost every file.
    static const QSet<QString> kNoiseFrames = {"APIC", "PIC", "covr"};
    QSet<QString> unsupportedKeys;
    for (const TagLib::PropertyMap &props : perFileProps)
        for (const TagLib::String &u : props.unsupportedData())
            unsupportedKeys.insert(QString::fromStdString(u.to8Bit(true)));
    unsupportedKeys.subtract(kNoiseFrames);

    QSettings s("MusicPlayer", "musicplayer");
    QString defaultCoreFields =
        "%title%\n%artist%\n%album%\n%albumartist%\n%track%\n%disc%\n%duration%\n%year%\n%genre%";
    QStringList coreTokens = parseTokenList(
        s.value("playlist/copyMenuCoreFields", defaultCoreFields).toString());

    QStringList ordered;
    QSet<QString> used;
    for (const QString &token : coreTokens) {
        QString key = coreTokenToPropertyKey(token, allKeys);
        if (!key.isEmpty() && allKeys.contains(key) && !used.contains(key)) {
            ordered << key;
            used.insert(key);
        }
    }
    QStringList remaining;
    for (const QString &key : allKeys)
        if (!used.contains(key))
            remaining << key;
    std::sort(remaining.begin(), remaining.end(), [](const QString &a, const QString &b) {
        return a.compare(b, Qt::CaseInsensitive) < 0;
    });
    ordered += remaining;

    QStringList unsupportedOrdered;
    for (const QString &k : unsupportedKeys) unsupportedOrdered << k;
    std::sort(unsupportedOrdered.begin(), unsupportedOrdered.end());

    m_originalKeys = allKeysSet;   // unsupported keys deliberately excluded — see saveTags()

    m_populating = true;
    m_table->setRowCount(ordered.size() + unsupportedOrdered.size());

    int row = 0;
    for (; row < ordered.size(); ++row) {
        const QString &key = ordered[row];

        auto *keyItem = new QTableWidgetItem(key);
        keyItem->setFlags(keyItem->flags() & ~Qt::ItemIsEditable);
        m_table->setItem(row, 0, keyItem);

        QTableWidgetItem *valueItem;
        if (conflicted.contains(key)) {
            valueItem = new QTableWidgetItem("<keep>");
            valueItem->setData(Qt::UserRole, kKeepPlaceholder);
            valueItem->setForeground(kKeepPlaceholderColor);
        } else {
            valueItem = new QTableWidgetItem(commonValue.value(key));
            valueItem->setData(Qt::UserRole, kNormalValue);
        }
        m_table->setItem(row, 1, valueItem);
    }

    for (const QString &key : unsupportedOrdered) {
        QString tip = key + " — not exposed as text by TagLib, can't be shown or edited here.";

        auto *keyItem = new QTableWidgetItem(key);
        keyItem->setFlags(keyItem->flags() & ~Qt::ItemIsEditable);
        keyItem->setToolTip(tip);
        m_table->setItem(row, 0, keyItem);

        auto *valueItem = new QTableWidgetItem("<unsupported>");
        valueItem->setFlags(valueItem->flags() & ~Qt::ItemIsEditable);
        valueItem->setData(Qt::UserRole, kUnsupportedReadOnly);
        valueItem->setForeground(kKeepPlaceholderColor);
        valueItem->setToolTip(tip);
        m_table->setItem(row, 1, valueItem);
        ++row;
    }

    m_populating = false;
    return true;
}

// ---------------------------------------------------------------------------
// Rows still showing <keep> are skipped — every file keeps its own value.
// Unsupported rows are skipped too — there's nothing to write. Every other
// row (blank or not) is applied identically to every file; blank now means
// "write a blank value", not "delete" — the Remove button (below) is the
// only deliberate deletion path.
bool TagEditorDialog::saveTags()
{
    struct Edit { QString key; QString value; bool erase; };
    QList<Edit> edits;
    QSet<QString> currentKeys;

    for (int row = 0; row < m_table->rowCount(); ++row) {
        QString key = m_table->item(row, 0)->text().trimmed().toUpper();
        if (key.isEmpty()) continue;   // an "Add New" row the user never named

        QTableWidgetItem *valueItem = m_table->item(row, 1);
        int kind = valueItem->data(Qt::UserRole).toInt();
        if (kind == kUnsupportedReadOnly) continue;   // never written — see loadTags()

        currentKeys.insert(key);
        if (kind == kKeepPlaceholder) continue;

        edits << Edit{key, valueItem->text(), false};
    }

    for (const QString &key : m_originalKeys - currentKeys)
        edits << Edit{key, QString(), true};   // row deleted via "Remove"

    bool anyFailed = false;
    QStringList unsupportedAll;
    QStringList blankDroppedAll;

    for (const QString &path : m_filePaths) {
        TagLib::FileRef ref(path.toUtf8().constData());
        if (ref.isNull() || !ref.file()) { anyFailed = true; continue; }

        TagLib::PropertyMap props = ref.file()->properties();
        for (const Edit &e : edits) {
            TagLib::String tkey(e.key.toUtf8().constData(), TagLib::String::UTF8);
            if (e.erase)
                props.erase(tkey);
            else
                props.replace(tkey, TagLib::StringList(
                                        TagLib::String(e.value.toUtf8().constData(), TagLib::String::UTF8)));
        }

        TagLib::PropertyMap unsupported = ref.file()->setProperties(props);
        if (!ref.save()) { anyFailed = true; continue; }

        for (auto it = unsupported.begin(); it != unsupported.end(); ++it) {
            QString k = QString::fromStdString(it->first.to8Bit(true));
            if (!unsupportedAll.contains(k)) unsupportedAll << k;
        }

        TagLib::PropertyMap after = ref.file()->properties();

        // Some formats (Vorbis comments — FLAC/OGG/Opus, confirmed from
        // source) silently refuse to store a blank value at all, and
        // setProperties() doesn't flag it as unsupported either — so check
        // directly by re-reading what actually landed on disk.
        for (const Edit &e : edits) {
            if (e.erase || !e.value.isEmpty()) continue;
            TagLib::String tkey(e.key.toUtf8().constData(), TagLib::String::UTF8);
            if (!after.contains(tkey) && !blankDroppedAll.contains(e.key))
                blankDroppedAll << e.key;
        }

        QHash<QString, QString> tagsNow;
        for (auto it = after.begin(); it != after.end(); ++it) {
            QString k = QString::fromStdString(it->first.to8Bit(true)).toLower();
            QString v = it->second.isEmpty() ? QString()
                                             : QString::fromStdString(it->second.front().to8Bit(true));
            tagsNow.insert(k, v);
        }
        emit tagsSaved(path, tagsNow);
    }

    if (anyFailed)
        QMessageBox::warning(this, "Edit Tags",
                             "One or more files could not be saved — check they're not read-only.");
    if (!unsupportedAll.isEmpty())
        QMessageBox::warning(this, "Edit Tags",
                             "This file format can't store these tags — they were skipped:\n"
                                 + unsupportedAll.join(", "));
    if (!blankDroppedAll.isEmpty())
        QMessageBox::warning(this, "Edit Tags",
                             "This file format can't store a blank value, so these weren't written "
                             "(non-blank values still work fine):\n" + blankDroppedAll.join(", "));

    m_originalKeys = currentKeys;
    return !anyFailed;
}

void TagEditorDialog::onApply() { saveTags(); }
void TagEditorDialog::onOk()    { if (saveTags()) accept(); }

// ---------------------------------------------------------------------------
void TagEditorDialog::onAddNewTag()
{
    int row = m_table->rowCount();
    m_table->insertRow(row);

    auto *keyItem = new QTableWidgetItem(QString());
    m_table->setItem(row, 0, keyItem);

    auto *valueItem = new QTableWidgetItem(QString());
    valueItem->setData(Qt::UserRole, kNormalValue);
    m_table->setItem(row, 1, valueItem);

    m_table->setCurrentCell(row, 0);
    m_table->editItem(keyItem);
}

void TagEditorDialog::onRemoveSelectedTags()
{
    QList<int> rows;
    for (const QModelIndex &idx : m_table->selectionModel()->selectedRows())
        rows << idx.row();
    std::sort(rows.begin(), rows.end(), std::greater<int>());
    for (int row : rows)
        m_table->removeRow(row);
}

// ---------------------------------------------------------------------------
void TagEditorDialog::onTagValueItemChanged(QTableWidgetItem *item)
{
    if (m_populating) return;
    if (item->column() != 1) return;
    if (item->data(Qt::UserRole).toInt() != kKeepPlaceholder) return;

    item->setData(Qt::UserRole, kNormalValue);
    item->setData(Qt::ForegroundRole, QVariant());
}
