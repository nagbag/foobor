
#pragma once

#include <QWidget>
#include <QListWidget>
#include <QLabel>
#include <QVBoxLayout>
#include <QStringList>

// One column in the browser panel (e.g. "Album Artist", "Genre", "Year").
// The header label is right-clickable and produces a field-picker menu.
// When there are multiple panes, selecting in pane[N] filters pane[N+1].
class BrowserPane : public QWidget
{
    Q_OBJECT
public:
    // Must stay in sync with fieldName() / fieldLabel() helpers below.
    enum class Field {
        AlbumArtist,
        Artist,
        Genre,
        Year,
        Folder
    };

    explicit BrowserPane(Field field, QWidget *parent = nullptr);

    // Replace list contents (preserves selection if the same value is present).
    void setItems(const QStringList &items);

    // Currently selected value, or empty string if nothing / "All …" selected.
    QString selectedValue() const;

    Field field() const { return m_field; }
    void  setField(Field f);

    // Human-readable label for a field.
    static QString fieldLabel(Field f);

    // Internal DB column name fragment used in queries.
    static QString fieldName(Field f);

signals:
    // Emitted when the user picks a value (including the "All …" row).
    void selectionChanged(const QString &value);

    // Context-menu actions forwarded to MainWindow.
    void fieldChangeRequested(BrowserPane *pane, Field newField);
    void addPaneRequested(BrowserPane *afterPane);
    void removePaneRequested(BrowserPane *pane);

private slots:
    void onHeaderContextMenu(const QPoint &pos);
    void onItemSelectionChanged();

private:
    Field        m_field;
    QLabel      *m_header  = nullptr;
    QListWidget *m_list    = nullptr;

    // The virtual "All …" entry at the top of every list.
    QString allItemText() const;
};
