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
        bool wasPlaceholder = item->data(Qt::UserRole).toBool();
        QString key     = m_table->item(row, 0)->text();
        QString initial = wasPlaceholder ? QString() : item->text();

        TagValueEditDialog dlg(key, initial, this);
        if (dlg.exec() != QDialog::Accepted) return;

        item->setText(dlg.value());
        item->setData(Qt::UserRole, false);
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
// Reads every file's PropertyMap, unions their keys, and flags any key
// whose value differs across files (a missing key counts as "") as a
// conflict — shown as the grey <keep> placeholder rather than a real value.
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

    m_originalKeys = allKeysSet;

    m_populating = true;
    m_table->setRowCount(ordered.size());
    for (int row = 0; row < ordered.size(); ++row) {
        const QString &key = ordered[row];

        auto *keyItem = new QTableWidgetItem(key);
        keyItem->setFlags(keyItem->flags() & ~Qt::ItemIsEditable);
        m_table->setItem(row, 0, keyItem);

        QTableWidgetItem *valueItem;
        if (conflicted.contains(key)) {
            valueItem = new QTableWidgetItem("<keep>");
            valueItem->setData(Qt::UserRole, true);
            valueItem->setForeground(kKeepPlaceholderColor);
        } else {
            valueItem = new QTableWidgetItem(commonValue.value(key));
        }
        m_table->setItem(row, 1, valueItem);
    }
    m_populating = false;

    return true;
}

// ---------------------------------------------------------------------------
// Rows still showing <keep> are skipped entirely — every file keeps
// whatever it already had. Every other row (real value, possibly blank) is
// applied identically to every file: blank means erase, non-blank means
// replace. Rows deleted via "Remove" since load/last save get erased too.
bool TagEditorDialog::saveTags()
{
    struct Edit { QString key; QString value; bool erase; };
    QList<Edit> edits;
    QSet<QString> currentKeys;

    for (int row = 0; row < m_table->rowCount(); ++row) {
        QString key = m_table->item(row, 0)->text().trimmed().toUpper();
        if (key.isEmpty()) continue;   // an "Add New" row the user never named
        currentKeys.insert(key);

        QTableWidgetItem *valueItem = m_table->item(row, 1);
        if (valueItem->data(Qt::UserRole).toBool()) continue;   // <keep> — untouched

        QString value = valueItem->text();
        edits << Edit{key, value, value.isEmpty()};
    }

    for (const QString &key : m_originalKeys - currentKeys)
        edits << Edit{key, QString(), true};   // row deleted via "Remove"

    bool anyFailed = false;
    QStringList unsupportedAll;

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
    m_table->setItem(row, 1, new QTableWidgetItem(QString()));   // real (blank) value, not <keep>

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
// Any deliberate edit to a <keep> cell — even retyping "<keep>" verbatim —
// makes it a real value from here on: the grey styling is driven by the
// UserRole flag, not string content, so a literal "<keep>" value stays
// distinguishable from the placeholder.
void TagEditorDialog::onTagValueItemChanged(QTableWidgetItem *item)
{
    if (m_populating) return;
    if (item->column() != 1) return;
    if (!item->data(Qt::UserRole).toBool()) return;

    item->setData(Qt::UserRole, false);
    item->setData(Qt::ForegroundRole, QVariant());
}
