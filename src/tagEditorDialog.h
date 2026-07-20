#pragma once

#include <QDialog>
#include <QString>
#include <QHash>
#include <QStringList>

class QTableWidget;

class TagEditorDialog : public QDialog
{
    Q_OBJECT
public:
    explicit TagEditorDialog(const QString &filePath, QWidget *parent = nullptr);

    // False if the file's tags couldn't be read — a warning has already
    // been shown from the constructor; caller should just discard the
    // dialog without showing it.
    bool isValid() const { return m_valid; }

signals:
    // Fired after every successful write (both Apply and OK count).
    // tags: the complete current tag set, lower-cased keys — same shape
    // TagLoader produces, so it goes straight into PlaylistWidget::applyTagEdit().
    void tagsSaved(const QString &filePath, const QHash<QString, QString> &tags);

private slots:
    void onApply();
    void onOk();

private:
    bool loadTags();
    bool saveTags();

    QString       m_filePath;
    QTableWidget *m_table = nullptr;
    bool          m_valid = false;

    // Raw (original-case) TagLib property keys, parallel to table rows.
    QStringList   m_rowKeys;
};
