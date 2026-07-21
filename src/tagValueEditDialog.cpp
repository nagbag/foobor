
#include "tagValueEditDialog.h"

#include <QPlainTextEdit>
#include <QVBoxLayout>
#include <QDialogButtonBox>

TagValueEditDialog::TagValueEditDialog(const QString &tagKey, const QString &initialValue,
                                       QWidget *parent)
    : QDialog(parent)
{
    setWindowTitle(tagKey);
    resize(520, 560);

    auto *layout = new QVBoxLayout(this);

    m_editor = new QPlainTextEdit(this);
    m_editor->setPlainText(initialValue);
    layout->addWidget(m_editor, 1);

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    layout->addWidget(buttons);

    m_editor->setFocus();
}

QString TagValueEditDialog::value() const
{
    return m_editor->toPlainText();
}
