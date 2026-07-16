
#pragma once

#include "database.h"

#include <QAbstractListModel>
#include <QHash>
#include <QPixmap>
#include <QImage>

// AlbumListModel — one row per album group (one grid tile).
//
// Wraps Database::AlbumGroup with the two bits of state the UI needs beyond
// what the DB gives us: which variant is currently active for display, and
// a small per-variant art cache (so flipping variants via the context menu
// doesn't re-request art CoverLoader already delivered once).
//
// Row identity is stable across variant switches: always
// group.defaultVariant.id — the same "albumId" key MainWindow used for
// m_albumButtons/m_albumVariants/m_selectedVariant today.
class AlbumListModel : public QAbstractListModel
{
    Q_OBJECT

public:
    enum Roles {
        AlbumIdRole = Qt::UserRole + 1,   // int, stable per row
        YearRole,                         // int, active variant's year
        HasVariantsRole                   // bool
    };

    explicit AlbumListModel(QObject *parent = nullptr);

    int      rowCount(const QModelIndex &parent = QModelIndex()) const override;
    QVariant data(const QModelIndex &index, int role = Qt::DisplayRole) const override;
    Qt::ItemFlags flags(const QModelIndex &index) const override;

    // Replaces the grid-clearing/rebuilding loop in loadAlbumCovers().
    void setGroups(const QList<Database::AlbumGroup> &groups);

    QModelIndex indexForAlbumId(int albumId) const;

    // Called from MainWindow::onCoverReady() instead of touching a button.
    void updateCoverImage(int albumId, const QImage &image);

    // Called from AlbumGridView's variant context menu (Phase 2/3) instead
    // of the old "swap button art / relabel" block.
    void setActiveVariant(int albumId, int variantId);

    // Typed accessors for callers that already know the concrete model type,
    // instead of round-tripping through data()/QVariant.
    int          albumIdAt(const QModelIndex &index) const;
    int          activeVariantIdAt(const QModelIndex &index) const;
    Album        activeAlbumAt(const QModelIndex &index) const;
    QList<Album> variantsAt(const QModelIndex &index) const;

    // Same as activeVariantIdAt(), for callers that only have an album id
    // and no QModelIndex (PlaylistWidget's drop signals). Falls back to
    // returning albumId itself if the row isn't found — matches the
    // QMap::value(key, default) semantics this replaces.
    int activeVariantIdForAlbumId(int albumId) const;

signals:
    // Fired when setActiveVariant() picks a variant whose art isn't cached
    // yet. MainWindow forwards this to CoverLoader exactly as the old
    // context-menu handler did.
    void coverNeeded(int albumId, QString artPath);

private:
    struct AlbumRow {
        Database::AlbumGroup group;
        int activeVariantId = -1;
        QHash<int, QPixmap> variantArt;   // variantId -> loaded art
    };

    const Album &activeAlbumRef(const AlbumRow &row) const;
    int rowForAlbumId(int albumId) const;   // -1 if not found

    QList<AlbumRow> m_rows;
    QHash<int, int> m_albumIdToRow;
};
