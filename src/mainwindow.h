#pragma once

#include "database.h"
#include "scanner.h"
#include "artwidget.h"
#include "balatrowidget.h"
#include "spectrumanalyzer.h"
#include "spectrumwidget.h"

// in private members:


#include <QMainWindow>
#include <QListWidget>
#include <QListWidgetItem>
#include <QPushButton>
#include <QLabel>
#include <QThread>
#include <QScrollArea>
#include <QSlider>
#include <QMediaPlayer>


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
    void onTrackDoubleClicked(QListWidgetItem *item);
    void onScanFinished(int added, int updated);
    void onFileScanned(const QString &path);
    void onArtistSelected(int row);

    // Playback slots
    void onPlayPauseClicked();
    void onMediaStatusChanged(QMediaPlayer::MediaStatus status);
    void onDurationChanged(qint64 duration);
    void onPositionChanged(qint64 position);
    void onSeekBarMoved(int value);
    void onVolumeChanged(int value);

private:
    void setupUi();
    void loadArtists();
    void loadAlbumCovers(int artistId);
    void playTrack(const QString &filePath);
    void playNext();
    void loadTheme(const QString &filePath);
    void extractColorPalette(const QPixmap &pixmap);
    void showPaletteSwatches(const QHash<QString, QColor> &swatches);

    BalatroBgWidget *m_bgWidget = nullptr;

    SpectrumAnalyzer *m_spectrumAnalyzer = nullptr;
    SpectrumWidget   *m_spectrumWidget2  = nullptr;   // rename to avoid clash with old QWidget*


    QWidget *m_artistPanel = nullptr;
    QWidget *m_albumPanel = nullptr;
    QWidget *m_spectrumPanel = nullptr;
    //QWidget *m_lyricPanel = nullptr;
    QWidget *m_playlistPanel = nullptr;
    QHash<QString, QString> m_themeMap;   // key: UI-area, value: swatch name
    QScrollArea *m_albumScroll = nullptr;

    // Core
    Database      *m_db;
    Scanner       *m_scanner;
    QThread       *m_scanThread;
    QFrame *m_transportFrame = nullptr;

    // Playback
    QMediaPlayer  *m_player;
    int            m_currentPlaylistRow = -1;
    bool           m_seekBarBeingDragged = false;

    // Transport bar widgets
    QPushButton   *m_playPauseButton;
    QSlider       *m_seekBar;
    QSlider       *m_volumeSlider;
    QLabel        *m_timeLabel;

    // Top row panels
    ArtWidget     *m_nowPlayingArt;
    QWidget       *m_nowPlayingPanel;
    QListWidget   *m_artistList;
    QWidget       *m_albumGrid;
    QLayout       *m_albumGridLayout;
    QWidget       *m_spectrumWidget;

    // Bottom row panels
    // QLabel        *m_lyricView;
    QWidget       *m_palettePanel = nullptr;
    QWidget       *m_paletteView = nullptr;
    QListWidget   *m_playlistView;

    // Toolbar
    QPushButton   *m_scanButton;
    QPushButton   *m_refreshButton;
    QLabel        *m_statusLabel;
};

