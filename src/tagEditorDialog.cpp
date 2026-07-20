#include "tagEditorDialog.h"

#include <taglib/fileref.h>
#include <taglib/tpropertymap.h>

#include <QTableWidget>
#include <QTableWidgetItem>
#include <QHeaderView>
#include <QVBoxLayout>
#include <QDialogButtonBox>
#include <QPushButton>
#include <QMessageBox>
#include <QSettings>
#include <QLabel>
#include <QFileInfo>
#include <QSet>
#include <algorithm>

// Mirrors PlaylistWidget::buildCopyMenu()'s local parseTokenList() lambda —
// duplicated since that one isn't exposed from playlistWidget.h. Keep both
// in sync if the %token% parsing rules ever change.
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

// Maps a copy-menu core token to the raw TagLib property key it corresponds
// to, for row ORDERING only — TagLib's PropertyMap keys are fixed strings
// (see tpropertymap.h's documented "well-known tags"), not the same
// spelling as the %token% names used elsewhere. "duration" has no tag
// equivalent (computed from audio properties, not stored) and is
// deliberately unmapped. "year" tries both spellings TagLib documents,
// since which one a given file has depends on how it was tagged.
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

TagEditorDialog::TagEditorDialog(const QString &filePath, QWidget *parent)
    : QDialog(parent), m_filePath(filePath)
{
    setWindowTitle("Edit Tags — " + QFileInfo(filePath).fileName());
    resize(480, 520);

    auto *layout = new QVBoxLayout(this);

    auto *pathLabel = new QLabel(filePath, this);
    pathLabel->setWordWrap(true);
    pathLabel->setStyleSheet("color: #888;");
    layout->addWidget(pathLabel);

    m_table = new QTableWidget(this);
    m_table->setColumnCount(2);
    m_table->setHorizontalHeaderLabels({"Tag", "Value"});
    m_table->horizontalHeader()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
    m_table->horizontalHeader()->setSectionResizeMode(1, QHeaderView::Stretch);
    m_table->verticalHeader()->setVisible(false);
    layout->addWidget(m_table, 1);

    auto *buttons = new QDialogButtonBox(
        QDialogButtonBox::Ok | QDialogButtonBox::Apply | QDialogButtonBox::Cancel, this);
    connect(buttons, &QDialogButtonBox::accepted, this, &TagEditorDialog::onOk);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    connect(buttons->button(QDialogButtonBox::Apply), &QPushButton::clicked,
            this, &TagEditorDialog::onApply);
    layout->addWidget(buttons);

    m_valid = loadTags();
}

// ---------------------------------------------------------------------------
bool TagEditorDialog::loadTags()
{
    TagLib::FileRef ref(m_filePath.toUtf8().constData());
    if (ref.isNull() || !ref.file()) {
        QMessageBox::warning(this, "Edit Tags", "Could not read tags from:\n" + m_filePath);
        return false;
    }

    TagLib::PropertyMap props = ref.file()->properties();

    QStringList allKeys;
    for (auto it = props.begin(); it != props.end(); ++it)
        allKeys << QString::fromStdString(it->first.to8Bit(true));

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

    m_rowKeys = ordered;
    m_table->setRowCount(ordered.size());

    for (int row = 0; row < ordered.size(); ++row) {
        const QString &key = ordered[row];
        TagLib::StringList values =
            props.value(TagLib::String(key.toUtf8().constData(), TagLib::String::UTF8));
        QString value = values.isEmpty() ? QString()
                                         : QString::fromStdString(values.front().to8Bit(true));

        auto *keyItem = new QTableWidgetItem(key);
        keyItem->setFlags(keyItem->flags() & ~Qt::ItemIsEditable);
        m_table->setItem(row, 0, keyItem);
        m_table->setItem(row, 1, new QTableWidgetItem(value));
    }

    return true;
}

// ---------------------------------------------------------------------------
// Rewritten each save from a fresh read, with only the edited rows' keys
// replaced/erased — everything else round-trips untouched. Clearing a
// Value cell removes that tag rather than writing an empty string.
bool TagEditorDialog::saveTags()
{
    TagLib::FileRef ref(m_filePath.toUtf8().constData());
    if (ref.isNull() || !ref.file()) {
        QMessageBox::warning(this, "Edit Tags",
                             "Could not reopen file to save tags:\n" + m_filePath);
        return false;
    }

    TagLib::PropertyMap props = ref.file()->properties();

    for (int row = 0; row < m_rowKeys.size(); ++row) {
        TagLib::String key(m_rowKeys[row].toUtf8().constData(), TagLib::String::UTF8);
        QString value = m_table->item(row, 1)->text();

        if (value.isEmpty())
            props.erase(key);
        else
            props.replace(key, TagLib::StringList(
                                   TagLib::String(value.toUtf8().constData(), TagLib::String::UTF8)));
    }

    TagLib::PropertyMap unsupported = ref.file()->setProperties(props);

    if (!ref.save()) {
        QMessageBox::warning(this, "Edit Tags",
                             "Failed to save tags — file may be read-only:\n" + m_filePath);
        return false;
    }

    if (!unsupported.isEmpty()) {
        QStringList badKeys;
        for (auto it = unsupported.begin(); it != unsupported.end(); ++it)
            badKeys << QString::fromStdString(it->first.to8Bit(true));
        QMessageBox::warning(this, "Edit Tags",
                             "This file format can't store these tags — they were skipped:\n"
                                 + badKeys.join(", "));
    }

    QHash<QString, QString> result;
    for (int row = 0; row < m_rowKeys.size(); ++row)
        result.insert(m_rowKeys[row].toLower(), m_table->item(row, 1)->text());

    emit tagsSaved(m_filePath, result);
    return true;
}

void TagEditorDialog::onApply() { saveTags(); }
void TagEditorDialog::onOk()    { if (saveTags()) accept(); }
