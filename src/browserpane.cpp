
#include "browserpane.h"

#include <QMenu>
#include <QAction>
#include <QActionGroup>

// ---------------------------------------------------------------------------
BrowserPane::BrowserPane(Field field, QWidget *parent)
    : QWidget(parent), m_field(field)
{
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(2);

    // Header label — shows current field name, right-click opens menu.
    m_header = new QLabel(fieldLabel(m_field), this);
    m_header->setAlignment(Qt::AlignCenter);
    m_header->setStyleSheet("font-weight: bold; padding: 2px 4px;");
    m_header->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(m_header, &QLabel::customContextMenuRequested,
            this, &BrowserPane::onHeaderContextMenu);
    layout->addWidget(m_header);

    m_list = new QListWidget(this);
    m_list->setSelectionMode(QAbstractItemView::SingleSelection);
    m_list->setFrameShape(QFrame::NoFrame);
    connect(m_list, &QListWidget::itemSelectionChanged,
            this, &BrowserPane::onItemSelectionChanged);
    layout->addWidget(m_list, 1);
}

// ---------------------------------------------------------------------------
QString BrowserPane::fieldLabel(Field f)
{
    switch (f) {
    case Field::AlbumArtist: return "Album Artist";
    case Field::Artist:      return "Artist";
    case Field::Genre:       return "Genre";
    case Field::Year:        return "Year";
    case Field::Folder:      return "Folder";
    }
    return {};
}

QString BrowserPane::fieldName(Field f)
{
    switch (f) {
    case Field::AlbumArtist: return "album_artist";
    case Field::Artist:      return "artist";
    case Field::Genre:       return "genre";
    case Field::Year:        return "year";
    case Field::Folder:      return "folder";
    }
    return {};
}

QString BrowserPane::allItemText() const
{
    return "All " + fieldLabel(m_field) + "s";
}

// ---------------------------------------------------------------------------
void BrowserPane::setField(Field f)
{
    m_field = f;
    m_header->setText(fieldLabel(m_field));
    m_list->clear();
}

// ---------------------------------------------------------------------------
void BrowserPane::setItems(const QStringList &items)
{
    // Remember current selection so we can re-select it after repopulating.
    QString prev = selectedValue();

    // Block signals while rebuilding to avoid spurious selectionChanged fires.
    QSignalBlocker blocker(m_list);

    m_list->clear();

    // "All …" virtual entry always at top.
    auto *allItem = new QListWidgetItem(allItemText(), m_list);
    allItem->setData(Qt::UserRole, QString()); // empty = "all"

    for (const QString &s : items) {
        auto *item = new QListWidgetItem(s, m_list);
        item->setData(Qt::UserRole, s);
    }

    // Restore previous selection if still present, else select "All …".
    if (!prev.isEmpty()) {
        for (int i = 0; i < m_list->count(); ++i) {
            if (m_list->item(i)->data(Qt::UserRole).toString() == prev) {
                m_list->setCurrentRow(i);
                return;
            }
        }
    }
    m_list->setCurrentRow(0); // default: "All …"
}

// ---------------------------------------------------------------------------
QString BrowserPane::selectedValue() const
{
    QListWidgetItem *item = m_list->currentItem();
    if (!item) return {};
    return item->data(Qt::UserRole).toString(); // empty for "All …" row
}

// ---------------------------------------------------------------------------
void BrowserPane::onItemSelectionChanged()
{
    emit selectionChanged(selectedValue());
}

// ---------------------------------------------------------------------------
void BrowserPane::onHeaderContextMenu(const QPoint &pos)
{
    QMenu menu(this);

    // ── Field selector ──────────────────────────────────────────────────────
    auto *fieldGroup = new QActionGroup(&menu);
    fieldGroup->setExclusive(true);

    const QList<Field> allFields = {
        Field::AlbumArtist,
        Field::Artist,
        Field::Genre,
        Field::Year,
        Field::Folder
    };

    for (Field f : allFields) {
        auto *act = menu.addAction(fieldLabel(f));
        act->setCheckable(true);
        act->setChecked(f == m_field);
        fieldGroup->addAction(act);
        connect(act, &QAction::triggered, this, [this, f]{
            emit fieldChangeRequested(this, f);
        });
    }

    menu.addSeparator();

    // ── Pane management ─────────────────────────────────────────────────────
    auto *addAct = menu.addAction("Add grouping");
    connect(addAct, &QAction::triggered, this, [this]{
        emit addPaneRequested(this);
    });

    auto *removeAct = menu.addAction("Remove this grouping");
    // Disabling is handled in MainWindow based on pane count, but we can
    // emit regardless — MainWindow will guard against removing the last pane.
    connect(removeAct, &QAction::triggered, this, [this]{
        emit removePaneRequested(this);
    });

    menu.exec(m_header->mapToGlobal(pos));
}
