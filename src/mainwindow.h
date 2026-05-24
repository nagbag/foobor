#pragma once

#include "database.h"
#include "scanner.h"
#include "artwidget.h"
#include "balatrowidget.h"
#include "spectrumanalyzer.h"
#include "spectrumwidget.h"
#include "GStPlayer.h"
#include "playlistWidget.h"
#include "settingsWindow.h"
#include "tagLoader.h"
#include "coverloader.h"
#include "lyricsloader.h"
#include "lyricswidget.h"
//#include "palettegenerator.h"

#include <QMainWindow>
#include <QListWidget>
#include <QListWidgetItem>
#include <QPushButton>
#include <QLabel>
#include <QThread>
#include <QScrollArea>
#include <QSlider>
#include <QSettings>
#include <QCloseEvent>
#include <QSplitter>

class MainWindow : public QMainWindow
{
    Q_OBJECT

public:
    explicit MainWindow(QWidget *parent = nullptr);
    ~MainWindow();

private slots:
    void onScanClicked();
    void onRefreshClicked();
    void onAlbumClicked();
    void onAlbumDoubleClicked(QPushButton *btn);
    void onTrackDoubleClicked(const QString &filePath, int gstIndex);
    void onScanFinished(int added, int updated);
    void onFileScanned(const QString &path);
    void onArtistSelected(int row);

    // Playback slots
    void onPlayPauseClicked();
    void onTrackChanged(int index);
    void onPositionChanged(qint64 ms);
    void onDurationChanged(qint64 ms);
    void onVolumeChanged(int value);

private:
    void setupUi();
    void loadArtists();
    void loadAlbumCovers(const QList<Album> &albums);
    void playTrack(const QString &filePath);
    void rebuildGstPlaylist();
    void extractColorPalette(const QPixmap &pixmap);

    // Loads album tracks into playlist without starting playback.
    // Returns the list of entries that were loaded.
    QList<PlaylistEntry> albumEntries(int albumId);
    void selectAlbumButton(int albumId);

    SettingsWindow *m_settingsWindow = nullptr;
    QPixmap         m_currentArtPixmap;

    void onSettingsClicked();

    QThread   *m_tagThread  = nullptr;
    TagLoader *m_tagLoader  = nullptr;
    QThread     *m_coverThread  = nullptr;
    CoverLoader *m_coverLoader  = nullptr;

    QThread       *m_lyricsThread   = nullptr;
    LyricsLoader  *m_lyricsLoader   = nullptr;

    void startTagLoading();
    void onCoverReady(int albumId, const QImage &image);
    void onPaletteReady(const QHash<QString, QColor> &swatches);

    void saveLayout();
    void restoreLayout();
    void closeEvent(QCloseEvent *event) override;

    bool eventFilter(QObject *watched, QEvent *event) override;

    // GStreamer player
    GstPlayer        *m_gst             = nullptr;
    SpectrumAnalyzer *m_spectrumAnalyzer = nullptr;
    SpectrumWidget   *m_spectrumWidget2  = nullptr;
    BalatroBgWidget  *m_bgWidget         = nullptr;

    QWidget     *m_artistPanel   = nullptr;
    QWidget     *m_albumPanel    = nullptr;
    QWidget     *m_spectrumPanel = nullptr;
    QWidget     *m_playlistPanel = nullptr;
    QScrollArea *m_albumScroll   = nullptr;

    // Core
    Database  *m_db;
    Scanner   *m_scanner;
    QThread   *m_scanThread;
    QFrame    *m_transportFrame  = nullptr;

    // Playback state
    int   m_currentPlaylistRow   = -1;
    bool  m_seekBarBeingDragged  = false;

    // Album selection / drag state
    int      m_selectedAlbumId   = -1;   // which album button is highlighted
    QPoint   m_dragStartPos;             // mouse-press position for drag threshold
    int      m_dragAlbumId       = -1;   // album being dragged (-1 = none)
    bool     m_dragInProgress    = false;

    // Transport bar widgets
    QPushButton *m_playPauseButton;
    QSlider     *m_seekBar;
    QSlider     *m_volumeSlider;
    QLabel      *m_timeLabel;

    // Panels
    ArtWidget   *m_nowPlayingArt;
    QWidget     *m_nowPlayingPanel;
    QListWidget *m_artistList;
    QWidget     *m_albumGrid;
    QLayout     *m_albumGridLayout;
    QWidget     *m_spectrumWidget; // kept to avoid unused-member warning

    LyricsWidget   *m_lyricsWidget  = nullptr;
    QWidget        *m_lyricsPanel   = nullptr;

    QHash<int, QPushButton*> m_albumButtons;
    PlaylistWidget *m_playlistView;

    // Toolbar
    QPushButton *m_scanButton;
    QPushButton *m_refreshButton;
    QLabel      *m_statusLabel;

    QSplitter *m_mainSplit    = nullptr;
    QSplitter *m_topSplit     = nullptr;
    QSplitter *m_bottomSplit  = nullptr;
    QSplitter *m_artistAlbumSplit = nullptr;
};
