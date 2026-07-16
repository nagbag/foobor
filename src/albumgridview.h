#pragma once

#include <QListView>

class AlbumListModel;

// AlbumGridView — the album grid. View/selection config plus three
// self-contained overrides:
//   startDrag()        — drag-out to the playlist, ordered per the
//                        browser/multiAlbumOrder setting.
//   keyPressEvent()     — Return/Enter dispatch only; everything else
//                        (arrows, Space, Home/End, type-ahead) falls
//                        through to QListView's own default handling.
//   contextMenuEvent()  — variant picker, self-contained like
//                        PlaylistWidget::contextMenuEvent(); talks to the
//                        model directly, no MainWindow involvement.
class AlbumGridView : public QListView
{
    Q_OBJECT
public:
    explicit AlbumGridView(QWidget *parent = nullptr);

    void setModel(QAbstractItemModel *model) override;

signals:
    // Return/Enter on the current album. Deliberately not reusing Qt's own
    // activated() signal, which fires on click too depending on platform
    // style — this stays keyboard-only so single-click/double-click/Enter
    // can be configured independently.
    void albumEnterActivated(const QModelIndex &index);

protected:
    void startDrag(Qt::DropActions supportedActions) override;
    void keyPressEvent(QKeyEvent *event) override;
    void contextMenuEvent(QContextMenuEvent *event) override;

private:
    QList<int> orderedSelectedAlbumIds() const;

    AlbumListModel *m_model = nullptr;

    // Album ids in the order they entered the current selection — only
    // meaningful for the "selectionOrder" setting. Pruned on deselect;
    // also filtered against the live selection at use-time, so a stray
    // stale entry (e.g. surviving a model reset) can't leak into a drag.
    QList<int> m_selectionOrder;
};
