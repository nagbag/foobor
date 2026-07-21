#pragma once

#include <QDialog>
#include <QString>

class QPlainTextEdit;

class TagValueEditDialog : public QDialog
{
    Q_OBJECT
public:
    explicit TagValueEditDialog(const QString &tagKey, const QString &initialValue,
                                QWidget *parent = nullptr);

    QString value() const;

private:
    QPlainTextEdit *m_editor = nullptr;
};
