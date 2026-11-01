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

    void showInstrumental();
    void reloadSettings();   // re-reads lyric timing offsets from QSettings

    // Called every position tick — only does work in synced mode
    void setPosition(qint64 ms);

private:
    enum class Mode { None, Synced, Unsynced };

    void clearAll();
    void scrollToActive(bool animate);

    void updateWordHighlight(qint64 ms);
    void showMessage(const QString &text);

    Mode  m_mode = Mode::None;

    // Synced state
    QList<LyricLine>  m_lines;
    QList<QLabel*>    m_labels;
    int               m_activeLine = -1;

    qint64            m_lineOffsetMs   = 0;   // + = highlight lines earlier
    qint64            m_wordOffsetMs   = 0;   // + = highlight words earlier
    qint64            m_lastPositionMs = 0;   // so a settings change applies immediately while paused

    // Shared scroll area (used in both synced and unsynced modes)
    QScrollArea  *m_scroll;
    QWidget      *m_container;
    QVBoxLayout  *m_layout;

    // No-lyrics overlay label
    QLabel       *m_noLyricsLabel;
};
