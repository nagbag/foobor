#pragma once

#include <QStyledItemDelegate>

// AlbumTileDelegate — paints one album grid cell: art, title, year, and a
// variant-count badge. Same visual language as the old QPushButton tile
// (kAlbumButtonStyleSheet's 2px border on selection, "♪" placeholder), just
// painted from AlbumListModel's roles instead of button properties.
class AlbumTileDelegate : public QStyledItemDelegate
{
    Q_OBJECT
public:
    explicit AlbumTileDelegate(QObject *parent = nullptr);

    void  paint(QPainter *painter, const QStyleOptionViewItem &option,
               const QModelIndex &index) const override;
    QSize sizeHint(const QStyleOptionViewItem &option,
                   const QModelIndex &index) const override;
};
