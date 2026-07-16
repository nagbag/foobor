
#include "albumlistmodel.h"

AlbumListModel::AlbumListModel(QObject *parent)
    : QAbstractListModel(parent)
{
}

int AlbumListModel::rowCount(const QModelIndex &parent) const
{
    if (parent.isValid()) return 0;
    return m_rows.size();
}

QVariant AlbumListModel::data(const QModelIndex &index, int role) const
{
    if (!index.isValid() || index.row() < 0 || index.row() >= m_rows.size())
        return {};

    const AlbumRow &row = m_rows[index.row()];
    const Album &active = activeAlbumRef(row);

    switch (role) {
    case Qt::DisplayRole:
        return active.title;
    case Qt::DecorationRole: {
        auto it = row.variantArt.constFind(row.activeVariantId);
        if (it != row.variantArt.constEnd())
            return *it;
        return {};   // delegate paints the "♪" fallback
    }
    case AlbumIdRole:
        return row.group.defaultVariant.id;
    case YearRole:
        return active.year;
    case HasVariantsRole:
        return row.group.variants.size() > 1;
    default:
        return {};
    }
}
Qt::ItemFlags AlbumListModel::flags(const QModelIndex &index) const
{
    if (!index.isValid())
        return Qt::NoItemFlags;
    return Qt::ItemIsEnabled | Qt::ItemIsSelectable | Qt::ItemIsDragEnabled;
}

void AlbumListModel::setGroups(const QList<Database::AlbumGroup> &groups)
{
    beginResetModel();
    m_rows.clear();
    m_albumIdToRow.clear();
    m_rows.reserve(groups.size());
    for (const Database::AlbumGroup &g : groups) {
        AlbumRow row;
        row.group           = g;
        row.activeVariantId = g.defaultVariant.id;
        m_rows.append(row);
        m_albumIdToRow[g.defaultVariant.id] = m_rows.size() - 1;
    }
    endResetModel();
}

QModelIndex AlbumListModel::indexForAlbumId(int albumId) const
{
    int row = rowForAlbumId(albumId);
    return row < 0 ? QModelIndex() : index(row);
}

void AlbumListModel::updateCoverImage(int albumId, const QImage &image)
{
    int row = rowForAlbumId(albumId);
    if (row < 0 || image.isNull())
        return;

    int variantId = m_rows[row].activeVariantId;
    m_rows[row].variantArt[variantId] = QPixmap::fromImage(image);

    QModelIndex idx = index(row);
    emit dataChanged(idx, idx, {Qt::DecorationRole});
}

void AlbumListModel::setActiveVariant(int albumId, int variantId)
{
    int row = rowForAlbumId(albumId);
    if (row < 0) return;

    AlbumRow &r = m_rows[row];
    if (r.activeVariantId == variantId) return;
    r.activeVariantId = variantId;

    QModelIndex idx = index(row);
    emit dataChanged(idx, idx, {Qt::DisplayRole, Qt::DecorationRole, YearRole});

    if (!r.variantArt.contains(variantId)) {
        for (const Album &v : r.group.variants) {
            if (v.id == variantId) {
                if (!v.artPath.isEmpty())
                    emit coverNeeded(albumId, v.artPath);
                break;
            }
        }
    }
}

int AlbumListModel::albumIdAt(const QModelIndex &index) const
{
    return data(index, AlbumIdRole).toInt();
}

int AlbumListModel::activeVariantIdAt(const QModelIndex &index) const
{
    if (!index.isValid() || index.row() < 0 || index.row() >= m_rows.size())
        return -1;
    return m_rows[index.row()].activeVariantId;
}

int AlbumListModel::activeVariantIdForAlbumId(int albumId) const
{
    int row = rowForAlbumId(albumId);
    return row < 0 ? albumId : m_rows[row].activeVariantId;
}

Album AlbumListModel::activeAlbumAt(const QModelIndex &index) const
{
    if (!index.isValid() || index.row() < 0 || index.row() >= m_rows.size())
        return Album();
    return activeAlbumRef(m_rows[index.row()]);
}

QList<Album> AlbumListModel::variantsAt(const QModelIndex &index) const
{
    if (!index.isValid() || index.row() < 0 || index.row() >= m_rows.size())
        return {};
    return m_rows[index.row()].group.variants;
}

const Album &AlbumListModel::activeAlbumRef(const AlbumRow &row) const
{
    for (const Album &v : row.group.variants)
        if (v.id == row.activeVariantId)
            return v;
    return row.group.defaultVariant;
}

int AlbumListModel::rowForAlbumId(int albumId) const
{
    return m_albumIdToRow.value(albumId, -1);
}
