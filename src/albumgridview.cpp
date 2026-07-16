#include "albumgridview.h"
#include "albumtiledelegate.h"
#include "albumlistmodel.h"

#include <QDrag>
#include <QMimeData>
#include <QDataStream>
#include <QSettings>
#include <QItemSelectionModel>
#include <QKeyEvent>
#include <QContextMenuEvent>
#include <QMenu>
#include <QAction>
#include <QPixmap>
#include <QColor>
#include <algorithm>

static const char *kAlbumsMime = "application/x-albumids";

AlbumGridView::AlbumGridView(QWidget *parent)
    : QListView(parent)
{
    setViewMode(QListView::IconMode);
    setFlow(QListView::LeftToRight);
    setWrapping(true);
    setResizeMode(QListView::Adjust);      // reflows columns to panel width
    setUniformItemSizes(true);
    setMovement(QListView::Static);        // tiles don't rearrange within the grid
    setSpacing(8);
    setSelectionMode(QAbstractItemView::ExtendedSelection);
    setItemDelegate(new AlbumTileDelegate(this));

    setDragEnabled(true);
    setDragDropMode(QAbstractItemView::DragOnly);   // originates drags only, accepts none

    setStyleSheet(
        "QListView {"
        "  background: transparent;"
        "  border: none;"
        "}"
        "QRubberBand {"
        "  border: 1px solid rgba(255,255,255,0.8);"
        "  background: rgba(255,255,255,0.15);"
        "}"
        );
}

void AlbumGridView::setModel(QAbstractItemModel *model)
{
    QListView::setModel(model);
    m_model = qobject_cast<AlbumListModel *>(model);

    // selectionModel() only exists once a model is set, so the
    // selection-order tracking has to be wired up here, not the constructor.
    if (selectionModel()) {
        connect(selectionModel(), &QItemSelectionModel::selectionChanged, this,
                [this](const QItemSelection &selected, const QItemSelection &deselected) {
                    if (!m_model) return;
                    for (const QModelIndex &idx : deselected.indexes())
                        m_selectionOrder.removeAll(m_model->albumIdAt(idx));
                    for (const QModelIndex &idx : selected.indexes())
                        m_selectionOrder.append(m_model->albumIdAt(idx));
                });
    }
}

// ---------------------------------------------------------------------------
QList<int> AlbumGridView::orderedSelectedAlbumIds() const
{
    QModelIndexList indexes = selectionModel() ? selectionModel()->selectedIndexes() : QModelIndexList();
    if (indexes.isEmpty() || !m_model) return {};

    QSettings s("MusicPlayer", "musicplayer");
    QString mode = s.value("browser/multiAlbumOrder", "year").toString();

    if (mode == "selectionOrder") {
        QList<int> current;
        for (const QModelIndex &idx : indexes)
            current << m_model->albumIdAt(idx);

        QList<int> ordered;
        for (int id : m_selectionOrder)
            if (current.contains(id))
                ordered << id;
        for (int id : current)          // safety net for anything selectionChanged missed
            if (!ordered.contains(id))
                ordered << id;
        return ordered;
    }

    if (mode == "alpha") {
        std::sort(indexes.begin(), indexes.end(), [](const QModelIndex &a, const QModelIndex &b) {
            return a.data(Qt::DisplayRole).toString().compare(
                       b.data(Qt::DisplayRole).toString(), Qt::CaseInsensitive) < 0;
        });
    } else if (mode == "year") {
        std::sort(indexes.begin(), indexes.end(), [](const QModelIndex &a, const QModelIndex &b) {
            return a.data(AlbumListModel::YearRole).toInt() < b.data(AlbumListModel::YearRole).toInt();
        });
    } else {   // "onscreen" — default/fallback
        std::sort(indexes.begin(), indexes.end(), [](const QModelIndex &a, const QModelIndex &b) {
            return a.row() < b.row();
        });
    }

    QList<int> ordered;
    for (const QModelIndex &idx : indexes)
        ordered << m_model->albumIdAt(idx);
    return ordered;
}

// ---------------------------------------------------------------------------
void AlbumGridView::startDrag(Qt::DropActions /*supportedActions*/)
{
    QList<int> albumIds = orderedSelectedAlbumIds();
    if (albumIds.isEmpty()) return;

    QByteArray data;
    QDataStream stream(&data, QIODevice::WriteOnly);
    stream << albumIds;

    auto *mime = new QMimeData;
    mime->setData(kAlbumsMime, data);

    // Drag pixmap: representative art from the first dragged album, same
    // fallback the old per-button code used.
    QPixmap dragPm;
    if (m_model) {
        QModelIndex idx = m_model->indexForAlbumId(albumIds.first());
        QPixmap art = idx.data(Qt::DecorationRole).value<QPixmap>();
        if (!art.isNull())
            dragPm = art.scaled(64, 64, Qt::KeepAspectRatio, Qt::SmoothTransformation);
    }
    if (dragPm.isNull()) {
        dragPm = QPixmap(64, 64);
        dragPm.fill(QColor(80, 80, 80));
    }

    auto *drag = new QDrag(this);
    drag->setMimeData(mime);
    drag->setPixmap(dragPm);
    drag->setHotSpot(QPoint(dragPm.width() / 2, dragPm.height() / 2));
    drag->exec(Qt::CopyAction);
}

// ---------------------------------------------------------------------------
void AlbumGridView::keyPressEvent(QKeyEvent *event)
{
    if (event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter) {
        emit albumEnterActivated(currentIndex());
        event->accept();
        return;
    }
    QListView::keyPressEvent(event);   // arrows, Space, Home/End, type-ahead — all native
}

// ---------------------------------------------------------------------------
void AlbumGridView::contextMenuEvent(QContextMenuEvent *event)
{
    QModelIndex idx = indexAt(event->pos());
    if (!idx.isValid() || !m_model) return;

    QList<Album> variants = m_model->variantsAt(idx);
    if (variants.size() <= 1) return;   // no variants — nothing to offer

    int albumId          = m_model->albumIdAt(idx);
    int currentVariantId = m_model->activeVariantIdAt(idx);

    QMenu menu(this);
    menu.setStyleSheet(
        "QMenu { background-color: #222222; color: #cccccc; border: 1px solid #444444; padding: 4px; }"
        "QMenu::item { padding: 4px 20px 4px 20px; background: transparent; }"
        "QMenu::item:selected { background-color: rgba(255, 255, 255, 0.15); color: #ffffff; }"
        "QMenu::item:disabled { color: #555555; }"
        "QMenu::separator { height: 1px; background: #444444; margin: 4px 0px; }"
        );

    menu.addAction("Select Version:")->setEnabled(false);
    menu.addSeparator();

    for (const Album &variant : variants) {
        QAction *act = menu.addAction(variant.title);
        act->setCheckable(true);
        act->setChecked(variant.id == currentVariantId);
        connect(act, &QAction::triggered, this, [this, albumId, variant] {
            m_model->setActiveVariant(albumId, variant.id);
        });
    }

    menu.exec(event->globalPos());
}
