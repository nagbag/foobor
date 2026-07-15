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
#include "browserwidget.h"
#include "artistinfowidget.h"
#include "globalshortcutmanager.h"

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
#include <QMap>
#include <QElapsedTimer>
#include <QSet>
#include <QRubberBand>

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

    // Browser panel slots
    void onBrowserFieldsChanged();
    void onBrowserSelectionChanged(QMap<BrowserWidget::Field, QString> fieldValues, int summaryId);

    // Playback slots
    void onPlayPauseClicked();
    void onTrackChanged(int index);
    void onPositionChanged(qint64 ms);
    void onDurationChanged(qint64 ms);
    void onVolumeChanged(int value);

private:
    void setupUi();
    void loadArtists();
    void loadAlbumCovers(const QList<Database::AlbumGroup> &groups);
    void playTrack(const QString &filePath);
    void rebuildGstPlaylist();
    void extractColorPalette(const QPixmap &pixmap);

    QList<PlaylistEntry> albumEntries(int albumId);
    void selectAlbumButton(int albumId);
    void setAlbumSelection(const QSet<int> &albumIds);
    void clearAlbumSelection();

    // Browser helpers
    void refreshBrowserData();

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
    void applyVolumeRange();
    void pollExternalVolume();
    void closeEvent(QCloseEvent *event) override;

    bool eventFilter(QObject *watched, QEvent *event) override;

    // GStreamer player
    GstPlayer        *m_gst             = nullptr;
    SpectrumAnalyzer *m_spectrumAnalyzer = nullptr;
    SpectrumWidget   *m_spectrumWidget2  = nullptr;
    BalatroBgWidget  *m_bgWidget         = nullptr;

    QWidget     *m_albumPanel    = nullptr;
    QWidget     *m_spectrumPanel = nullptr;
    QWidget     *m_playlistPanel = nullptr;
    QScrollArea *m_albumScroll   = nullptr;

    // Browser panel
    BrowserWidget *m_browserWidget    = nullptr;
    QWidget       *m_browserContainer = nullptr;  // the makePanel() frame

    // Core
    Database  *m_db;
    Scanner   *m_scanner;
    QThread   *m_scanThread;
    QFrame    *m_transportFrame  = nullptr;

    // Playback state
    int   m_currentPlaylistRow   = -1;
    bool  m_seekBarBeingDragged  = false;

    // Album selection / drag state
    QSet<int> m_selectedAlbumIds;
    QPoint   m_dragStartPos;
    int      m_dragAlbumId       = -1;
    bool     m_dragInProgress    = false;

    // Rubber-band multi-select over empty space in the album panel
    QWidget     *m_albumScrollContents    = nullptr;
    QRubberBand *m_albumRubberBand        = nullptr;
    QPoint       m_albumRubberBandOrigin;
    bool         m_albumRubberBandPending = false;
    bool         m_albumRubberBandActive  = false;

    // Transport bar widgets
    QPushButton *m_playPauseButton;
    QSlider     *m_seekBar;
    QSlider     *m_volumeSlider;
    QLabel      *m_timeLabel;
    QTimer *m_volumeSyncTimer = nullptr;
    QElapsedTimer  m_lastExternalVolumeActivity;
    bool           m_volumeSyncBursting = false;
    bool    m_volumeSliderBeingDragged = false;
    bool    m_settingVolumeProgrammatically = false;

    // Panels
    ArtWidget   *m_nowPlayingArt;
    QWidget     *m_nowPlayingPanel;
    QWidget     *m_albumGrid;
    QLayout     *m_albumGridLayout;
    QWidget     *m_spectrumWidget;

    LyricsWidget   *m_lyricsWidget  = nullptr;
    QWidget        *m_lyricsPanel   = nullptr;

    QHash<int, QPushButton*> m_albumButtons;
    QHash<int, QLabel*> m_albumYearLabels;
    QHash<int, QLabel*> m_albumTitleLabels;
    PlaylistWidget *m_playlistView;

    // Toolbar
    QPushButton *m_scanButton;
    QPushButton *m_refreshButton;
    QLabel      *m_statusLabel;

    QSplitter *m_mainSplit    = nullptr;
    QSplitter *m_topSplit     = nullptr;
    QSplitter *m_bottomSplit  = nullptr;
    QSplitter *m_artistAlbumSplit = nullptr;
    QSplitter *m_albumInfoSplit   = nullptr;

    ArtistInfoWidget *m_artistInfoWidget = nullptr;

    QMap<int, QList<Album>> m_albumVariants;    // primaryId → all variants
    QMap<int, int>          m_selectedVariant;  // primaryId → active variantId

    QList<QPushButton*> m_albumButtonOrder;   // row-major creation order, for arrow-key nav + tab order
    QString             m_albumTypeaheadBuffer;
    QElapsedTimer       m_albumTypeaheadTimer;

    GlobalShortcutManager *m_shortcutManager = nullptr;

    void updateReplayGain();
    bool playlistIsSingleAlbum() const;

    void performAlbumEnterAction(QPushButton *btn);
    QPushButton *albumZoneEntryButton() const;

    void setupStatusBar();
    void updatePlaybackStateLabel(bool playing);
    void updateNowPlayingFormatLabel(const QString &filePath);
    void updateSelectionPlaytimeLabel();
    void updatePlaylistTotalDuration();

    QLabel *m_statusStateLabel      = nullptr;
    QLabel *m_statusSelectionLabel  = nullptr;
    QLabel *m_statusTimeLabel       = nullptr;
    QLabel *m_statusFormatLabel     = nullptr;
    QLabel *m_statusReplayGainLabel = nullptr;
    qint64  m_playlistTotalDurationMs = 0;
};
