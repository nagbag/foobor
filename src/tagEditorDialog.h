#pragma once

#include <QDialog>
#include <QString>
#include <QStringList>
#include <QHash>
#include <QSet>

class QTableWidget;
class QPushButton;
class QTableWidgetItem;

class TagEditorDialog : public QDialog
{
    Q_OBJECT
public:
    // filePaths: one or more files to edit together. With more than one,
    // any tag whose value differs across files shows as "<keep>" in grey
    // (mp3tag convention) rather than a real value. Leaving a <keep> cell
    // alone leaves every file's own existing value untouched on save;
    // editing it — even to blank — applies the new value to every file.
    explicit TagEditorDialog(const QStringList &filePaths, QWidget *parent = nullptr);

    bool isValid() const { return m_valid; }

signals:
    // Fired once PER FILE after every successful write (Apply and OK both
    // count) — tags is that file's complete post-save tag set, lower-cased
    // keys, same shape TagLoader produces.
    void tagsSaved(const QString &filePath, const QHash<QString, QString> &tags);

private slots:
    void onApply();
    void onOk();
    void onAddNewTag();
    void onRemoveSelectedTags();
    void onTagValueItemChanged(QTableWidgetItem *item);

private:
    bool loadTags();
    bool saveTags();

    QStringList   m_filePaths;
    QTableWidget *m_table        = nullptr;
    QPushButton  *m_removeButton = nullptr;
    bool          m_valid = false;
    bool          m_populating = false;   // suppresses onTagValueItemChanged during loadTags()

    // Keys present as rows as of the last successful load/save — diffed
    // against the table's current keys at save time so rows deleted via
    // "Remove" actually get erased from every file.
    QSet<QString> m_originalKeys;
};
