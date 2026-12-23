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
#include "albumlistmodel.h"
#include "albumgridview.h"
#include "artistinfowidget.h"
#include "globalshortcutmanager.h"
#include "lastfmscrobbler.h"
#include "updater.h"

#include <QMainWindow>
#include <QListWidget>
#include <QListWidgetItem>
#include <QPushButton>
#include <QLabel>
#include <QAction>
#include <QThread>
#include <QScrollArea>
#include <QSlider>
#include <QSettings>
#include <QCloseEvent>
#include <QSplitter>
#include <QMap>
#include <QElapsedTimer>
#include <QSet>

class MainWindow : public QMainWindow
{
    Q_OBJECT

public:
    explicit MainWindow(QWidget *parent = nullptr);
    ~MainWindow();

private slots:
    void onScanClicked();
    void onRefreshClicked();
    void onAlbumClicked(const QModelIndex &index);
    void onAlbumDoubleClicked(const QModelIndex &index);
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
    void setupMenuBar();
    void applyPerformanceSettings();
    void loadArtists();
    void loadAlbumCovers(const QList<Database::AlbumGroup> &groups);
    void playTrack(const QString &filePath);
    void rebuildGstPlaylist();
    void extractColorPalette(const QPixmap &pixmap);

    QList<PlaylistEntry> albumEntries(int albumId);

    // Builds a PlaylistEntry straight from a file's tags (no DB) — used for
    // files dragged in from outside the app. Mirrors Scanner::processFile's
    // fallbacks so a dropped file looks the same as a library one.
    PlaylistEntry entryFromFile(const QString &filePath);

    // Browser helpers
    void refreshBrowserData();
    void navigateToArtist(const QString &name);   // jump to this artist's own page (band-member link click)

    SettingsWindow *m_settingsWindow = nullptr;
    QPixmap         m_currentArtPixmap;

    // View menu — kept in sync with Settings → Colours/Spectrum by
    // applyPerformanceSettings(), which both surfaces now funnel through.
    QAction *m_viewBgAnimAction   = nullptr;
    QAction *m_viewSpecAnimAction = nullptr;

    void onSettingsClicked();

    QThread   *m_tagThread  = nullptr;
    TagLoader *m_tagLoader  = nullptr;
    QThread     *m_coverThread  = nullptr;
    CoverLoader *m_coverLoader  = nullptr;

    LastfmScrobbler *m_lastfm = nullptr;
    Updater         *m_updater = nullptr;

    QThread       *m_lyricsThread   = nullptr;
    LyricsLoader  *m_lyricsLoader   = nullptr;

    void startTagLoading();
    void onCoverReady(int albumId, const QImage &image);
    void onPaletteReady(const QHash<QString, QColor> &swatches);

    void saveLayout();
    void restoreLayout();
    void restorePlaylistState();   // restores last session's playlist + current track, paused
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

    // Browser panel
    BrowserWidget *m_browserWidget    = nullptr;
    QWidget       *m_browserContainer = nullptr;  // the makePanel() frame

    // Set when browsing by the per-track Artist field (not Album Artist) —
    // holds the selected artist's name so albumEntries() loads only that
    // artist's tracks from a clicked album, not the whole album. Empty
    // whenever browsing by Album Artist, a summary row, or another field.
    // See onBrowserSelectionChanged() / albumEntries().
    QString m_currentArtistFilter;

    // Album panel
    AlbumListModel *m_albumModel    = nullptr;
    AlbumGridView  *m_albumGridView = nullptr;

    // Core
    Database  *m_db;
    Scanner   *m_scanner;
    QThread   *m_scanThread;
    QFrame    *m_transportFrame  = nullptr;

    // Playback state
    int   m_currentPlaylistRow   = -1;
    bool  m_seekBarBeingDragged  = false;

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

    PlaylistWidget *m_playlistView;

    // Toolbar
    QPushButton *m_scanButton;
    QPushButton *m_refreshButton;

    QSplitter *m_mainSplit    = nullptr;
    QSplitter *m_topSplit     = nullptr;
    QSplitter *m_bottomSplit  = nullptr;
    QSplitter *m_artistAlbumSplit = nullptr;
    QSplitter *m_albumInfoSplit   = nullptr;

    ArtistInfoWidget *m_artistInfoWidget = nullptr;

    GlobalShortcutManager *m_shortcutManager = nullptr;

    void updateReplayGain();
    bool playlistIsSingleAlbum() const;

    void performAlbumEnterAction(const QModelIndex &index);

    void setupStatusBar();
    void updatePlaybackStateLabel(bool playing);
    void updateNowPlayingFormatLabel(const QString &filePath);
    void updateSelectionPlaytimeLabel();
    void updatePlaylistTiming();

    QLabel *m_statusStateLabel      = nullptr;
    QLabel *m_statusSelectionLabel  = nullptr;
    QLabel *m_statusTimeLabel       = nullptr;
    QLabel *m_statusFormatLabel     = nullptr;
    QLabel *m_statusReplayGainLabel = nullptr;
    QLabel *m_statusScanLabel = nullptr;
    qint64  m_playlistTotalDurationMs = 0;
    qint64  m_playlistElapsedBeforeCurrentMs = 0;   // sum of durations of all tracks before the current one
};
