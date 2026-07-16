#include "albumtiledelegate.h"
#include "albumlistmodel.h"

#include <QPainter>

AlbumTileDelegate::AlbumTileDelegate(QObject *parent)
    : QStyledItemDelegate(parent)
{
}

void AlbumTileDelegate::paint(QPainter *painter, const QStyleOptionViewItem &option,
                              const QModelIndex &index) const
{
    painter->save();
    painter->setRenderHint(QPainter::Antialiasing);

    const int artSize = 120;
    const QRect cell = option.rect;
    QRect artRect(cell.left() + (cell.width() - artSize) / 2, cell.top() + 4, artSize, artSize);

    QPixmap pm = index.data(Qt::DecorationRole).value<QPixmap>();
    if (!pm.isNull()) {
        painter->drawPixmap(artRect, pm, pm.rect());
    } else {
        painter->setPen(QColor("#666666"));
        QFont noteFont = painter->font();
        noteFont.setPointSize(28);
        painter->setFont(noteFont);
        painter->drawText(artRect, Qt::AlignCenter, "♪");
    }

    if (option.state & QStyle::State_Selected) {
        painter->setPen(QPen(QColor(255, 255, 255, 191), 2));   // rgba(255,255,255,0.75)
        painter->setBrush(Qt::NoBrush);
        painter->drawRoundedRect(artRect.adjusted(1, 1, -1, -1), 4, 4);
    }

    int y = artRect.bottom() + 4;

    QRect titleRect(cell.left(), y, cell.width(), 32);
    painter->setPen(QColor("#e0e0e0"));
    QFont titleFont = painter->font();
    titleFont.setPointSize(9);
    painter->setFont(titleFont);
    painter->drawText(titleRect, Qt::AlignHCenter | Qt::TextWordWrap,
                      index.data(Qt::DisplayRole).toString());
    y = titleRect.bottom() + 4;

    int year = index.data(AlbumListModel::YearRole).toInt();
    QRect yearRect(cell.left(), y, cell.width(), 16);
    painter->setPen(QColor("#888888"));
    QFont yearFont = painter->font();
    yearFont.setPointSize(8);
    painter->setFont(yearFont);
    painter->drawText(yearRect, Qt::AlignHCenter, year ? QString::number(year) : QString());
    y = yearRect.bottom() + 4;

    if (index.data(AlbumListModel::HasVariantsRole).toBool()) {
        QRect variantRect(cell.left(), y, cell.width(), 14);
        painter->setPen(QColor("#666666"));
        QFont variantFont = painter->font();
        variantFont.setPointSize(7);
        painter->setFont(variantFont);
        painter->drawText(variantRect, Qt::AlignHCenter, "⊕ versions");
    }

    painter->restore();
}

QSize AlbumTileDelegate::sizeHint(const QStyleOptionViewItem &, const QModelIndex &) const
{
    // Fixed height reserves space for the variant badge line even when a
    // tile doesn't have one, so the grid stays uniform (needed for
    // setUniformItemSizes). Treat these numbers as a first pass — tune
    // once it's on screen.
    return QSize(128, 200);
}
