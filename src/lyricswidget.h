#pragma once
#include "lyricsloader.h"

#include <QWidget>
#include <QScrollArea>
#include <QLabel>
#include <QVBoxLayout>
#include <QList>

class LyricsWidget : public QWidget
{
    Q_OBJECT
public:
    explicit LyricsWidget(QWidget *parent = nullptr);

public slots:
    void showSynced(const QList<LyricLine> &lines);
    void showUnsynced(const QString &text);
    void showNoLyrics();

    // Called every position tick — only does work in synced mode
    void setPosition(qint64 ms);

private:
    enum class Mode { None, Synced, Unsynced };

    void clearAll();
    void scrollToActive(bool animate);

    Mode  m_mode = Mode::None;

    // Synced state
    QList<LyricLine>  m_lines;
    QList<QLabel*>    m_labels;
    int               m_activeLine = -1;

    // Shared scroll area (used in both synced and unsynced modes)
    QScrollArea  *m_scroll;
    QWidget      *m_container;
    QVBoxLayout  *m_layout;

    // No-lyrics overlay label
    QLabel       *m_noLyricsLabel;
};
