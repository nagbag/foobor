#include "mainwindow.h"
//#include "colorthief.h"
#include "palettegenerator.h"
//#include "doubleClick.h"
#include "tagLoader.h"
#include "lyricsloader.h"
#include "lyricswidget.h"
#include "browserwidget.h"

#include <taglib/fileref.h>
#include <taglib/tag.h>
#include <taglib/audioproperties.h>
#include <taglib/flacfile.h>
#include <taglib/mp4file.h>


#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QSplitter>
#include <QFileDialog>
#include <QStandardPaths>
#include <QMessageBox>
#include <QScrollArea>
#include <QGridLayout>
#include <QPixmap>
#include <QDebug>
#include <QFrame>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QDir>
#include <QtMath>
#include <QThread>
#include <QtConcurrent/QtConcurrent>
#include <QFutureWatcher>
#include <QDrag>
#include <QMimeData>
#include <QMouseEvent>
#include <QApplication>
#include <QMenu>
#include <QAction>
#include <QStatusBar>
#include <QKeyEvent>
#include <QStyle>
#include <QDataStream>

// test commit

static QWidget *makePanel(const QString &title, QWidget *content, QWidget *parent)
{
    auto *frame = new QFrame(parent);
    frame->setFrameShape(QFrame::StyledPanel);
    auto *vbox = new QVBoxLayout(frame);
    vbox->setContentsMargins(4, 4, 4, 4);
    vbox->setSpacing(4);
    auto *lbl = new QLabel("<b>" + title + "</b>", frame);
    lbl->setAlignment(Qt::AlignCenter);
    vbox->addWidget(lbl);
    vbox->addWidget(content, 1);
    return frame;
}

static double sliderToDisplayPercent(int sliderValue) { return sliderValue / 10.0; }
static int displayPercentToSlider(double percent) { return qRound(percent * 10.0); }
static constexpr int kVolumeSyncIdleMs       = 100;   // resting poll rate
static constexpr int kVolumeSyncBurstMs      = 10;    // poll rate while actively changing
static constexpr int kVolumeSyncBurstWindowMs = 2000; // how long to stay bursty after last change

static double displayToRawVolume(double displayPercent)
{
    QSettings s("MusicPlayer", "musicplayer");
    double min = s.value("volume/min", 0.0).toDouble();
    double max = s.value("volume/max", 100.0).toDouble();
    if (min > max) std::swap(min, max);
    return min + (displayPercent / 100.0) * (max - min);
}

static double rawToDisplayVolume(double rawPercent)
{
    QSettings s("MusicPlayer", "musicplayer");
    double min = s.value("volume/min", 0.0).toDouble();
    double max = s.value("volume/max", 100.0).toDouble();
    if (min > max) std::swap(min, max);
    if (max - min < 0.0001) return 0.0;
    return qBound(0.0, (rawPercent - min) / (max - min) * 100.0, 100.0);
}

static QString formatMs(qint64 ms)
{
    qint64 totalSecs = ms / 1000;
    qint64 hours = totalSecs / 3600;
    qint64 mins  = (totalSecs % 3600) / 60;
    qint64 secs  = totalSecs % 60;

    if (hours > 0)
        return QString("%1:%2:%3").arg(hours)
            .arg(mins, 2, 10, QChar('0'))
            .arg(secs, 2, 10, QChar('0'));

    return QString("%1:%2").arg(mins).arg(secs, 2, 10, QChar('0'));
}

static constexpr int kAlbumGridCols = 4;   // shared between loadAlbumCovers() and arrow-key nav

// Set once at button creation, never touched again. Selection is toggled
// purely via the "selected" dynamic property + a repolish, so there's no
// per-widget setStyleSheet() call left for an ancestor-level restyle to wipe.
static const char *kAlbumButtonStyleSheet =
    "QPushButton { border: 2px solid transparent; border-radius: 4px; }"
    "QPushButton[selected=\"true\"] { border: 2px solid rgba(255,255,255,0.75); border-radius: 4px; }";

// ---------------------------------------------------------------------------
MainWindow::MainWindow(QWidget *parent)
    : QMainWindow(parent)
{
    QString dbPath = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation)
                     + "/library.db";
    m_db = new Database();
    if (!m_db->open(dbPath))
        QMessageBox::critical(this, "Error", "Could not open database at:\n" + dbPath);

    m_scanThread = new QThread(this);
    m_scanner    = new Scanner(m_db);
    m_scanner->moveToThread(m_scanThread);
    m_scanThread->start();

    m_gst = new GstPlayer(this);
    m_gst->setVolume(70);

    m_spectrumAnalyzer = new SpectrumAnalyzer(this);

    connect(m_scanner, &Scanner::scanFinished,  this, &MainWindow::onScanFinished);
    connect(m_scanner, &Scanner::fileScanned,   this, &MainWindow::onFileScanned);
    connect(m_gst,     &GstPlayer::trackChanged,    this, &MainWindow::onTrackChanged);
    connect(m_gst,     &GstPlayer::positionChanged, this, &MainWindow::onPositionChanged);
    connect(m_gst,     &GstPlayer::durationChanged, this, &MainWindow::onDurationChanged);
    connect(m_gst,     &GstPlayer::playingChanged,  this,
            [this](bool playing){
                m_bgWidget->setPlaying(playing);
                updatePlaybackStateLabel(playing);
            });

    setupUi();  // m_playlistView created here

    m_shortcutManager = new GlobalShortcutManager(this);

    m_tagLoader = new TagLoader();
    m_tagThread = new QThread(this);
    m_tagLoader->moveToThread(m_tagThread);
    m_tagThread->start();

    m_coverLoader = new CoverLoader();
    m_coverThread = new QThread(this);
    m_coverLoader->moveToThread(m_coverThread);
    m_coverThread->start();
    connect(m_coverLoader, &CoverLoader::coverReady,
            this, &MainWindow::onCoverReady, Qt::QueuedConnection);

    connect(m_tagLoader, &TagLoader::tagsLoaded,
            m_playlistView, &PlaylistWidget::updateEntryTags,
            Qt::QueuedConnection);

    m_lyricsLoader = new LyricsLoader();
    m_lyricsThread = new QThread(this);
    m_lyricsLoader->moveToThread(m_lyricsThread);
    m_lyricsThread->start();
    connect(m_lyricsLoader, &LyricsLoader::syncedLyricsReady,
            m_lyricsWidget, &LyricsWidget::showSynced, Qt::QueuedConnection);
    connect(m_lyricsLoader, &LyricsLoader::unsyncedLyricsReady,
            m_lyricsWidget, &LyricsWidget::showUnsynced, Qt::QueuedConnection);
    connect(m_lyricsLoader, &LyricsLoader::noLyricsFound,
            m_lyricsWidget, &LyricsWidget::showNoLyrics, Qt::QueuedConnection);

    connect(m_settingsWindow, &SettingsWindow::hardScanRequested,
            this, [this](const QString &folder){
                m_statusLabel->setText("Scanning…");
                m_db->clearAll();   // safe on main thread before scan starts
                QMetaObject::invokeMethod(m_scanner, [this, folder]{
                    m_scanner->scan({folder}, Scanner::HardScan);
                });
            });

    connect(m_settingsWindow, &SettingsWindow::softScanRequested,
            this, [this](const QString &folder){
                m_statusLabel->setText("Scanning…");
                QMetaObject::invokeMethod(m_scanner, [this, folder]{
                    m_scanner->scan({folder}, Scanner::SoftScan);
                });
            });

    connect(m_shortcutManager, &GlobalShortcutManager::activated,
            this, [this](const QString &id) {
                if (id == "play_pause") {
                    onPlayPauseClicked();
                } else if (id == "next_track") {
                    QStringList paths = m_playlistView->filePaths();
                    int next = m_currentPlaylistRow + 1;
                    if (next < paths.size()) playTrack(paths[next]);
                } else if (id == "prev_track") {
                    QStringList paths = m_playlistView->filePaths();
                    int prev = m_currentPlaylistRow - 1;
                    if (prev >= 0) playTrack(paths[prev]);
                } else if (id == "vol_up") {
                    QSettings vs("MusicPlayer", "musicplayer");
                    double step = vs.value("volume/step", 5.0).toDouble();
                    double next = qMin(100.0, sliderToDisplayPercent(m_volumeSlider->value()) + step);
                    m_volumeSlider->setValue(displayPercentToSlider(next));
                } else if (id == "vol_down") {
                    QSettings vs("MusicPlayer", "musicplayer");
                    double step = vs.value("volume/step", 5.0).toDouble();
                    double next = qMax(0.0, sliderToDisplayPercent(m_volumeSlider->value()) - step);
                    m_volumeSlider->setValue(displayPercentToSlider(next));
                } else if (id == "seek_fwd") {
                    m_gst->seek(qMin((qint64)m_seekBar->maximum(),
                                     (qint64)m_seekBar->value() + 5000));
                } else if (id == "seek_back") {
                    m_gst->seek(qMax(0LL, (qint64)m_seekBar->value() - 5000));
                } else if (id == "open_settings") {
                    m_settingsWindow->openPage(SettingsWindow::PageLibrary);
                } else if (id == "invert_selection") {
                    m_playlistView->invertSelection();
                } else if (id == "remove_selected") {
                    m_playlistView->removeSelected();
                }
            });

    connect(m_settingsWindow, &SettingsWindow::shortcutsChanged,
            m_shortcutManager, &GlobalShortcutManager::reload);

    loadArtists();
}
// In mainwindow.cpp, near the top as file-scope helpers:
static QStringList loadVariantSuffixes()
{
    QSettings s("MusicPlayer", "musicplayer");
    if (!s.value("library/groupVariants", true).toBool())
        return {};
    QString raw = s.value("library/variantSuffixes",
                          "Deluxe\n"
                          "Deluxe Edition\n"
                          "Deluxe Version\n"
                          "Instrumental\n"
                          "Acoustic\n"
                          "Acoustic Version\n"
                          "Bonus Track Edition\n"
                          "Remastered\n"
                          "Remaster\n"
                          "Anniversary Edition\n"
                          "Expanded Edition\n"
                          "Special Edition"
                          ).toString();
    QStringList list;
    for (const QString &s : raw.split('\n', Qt::SkipEmptyParts))
        if (!s.trimmed().isEmpty())
            list << s.trimmed();
    return list;
}

static bool loadPreferFirstRelease()
{
    QSettings s("MusicPlayer", "musicplayer");
    return s.value("library/variantPrimary", "last").toString() == "first";
}

static bool loadPreferFirstDefault()
{
    QSettings s("MusicPlayer", "musicplayer");
    return s.value("library/variantDefault", "last").toString() == "first";
}

MainWindow::~MainWindow()
{
    m_scanThread->quit();
    m_scanThread->wait();
    delete m_scanner;

    m_tagThread->quit();
    m_tagThread->wait();
    delete m_tagLoader;

    m_coverThread->quit();
    m_coverThread->wait();
    delete m_coverLoader;

    m_lyricsThread->quit();
    m_lyricsThread->wait();
    delete m_lyricsLoader;

    delete m_db;
}

// ---------------------------------------------------------------------------
void MainWindow::setupUi()
{
    setWindowTitle("Music Player");

    m_bgWidget = new BalatroBgWidget(this);
    setCentralWidget(m_bgWidget);

    auto *central = new QWidget(m_bgWidget);
    central->setAttribute(Qt::WA_TranslucentBackground);
    auto *rootLayout = new QVBoxLayout(central);
    central->setGeometry(m_bgWidget->rect());
    connect(m_bgWidget, &BalatroBgWidget::resized, central,
            [central, this]{ central->setGeometry(m_bgWidget->rect()); });
    rootLayout->setContentsMargins(6, 6, 6, 6);
    rootLayout->setSpacing(4);

    // ── Toolbar ─────────────────────────────────────────────────────────────
    auto *toolbar   = new QHBoxLayout();
    m_statusLabel   = new QLabel("Ready", this);
    toolbar->addWidget(m_statusLabel);
    toolbar->addStretch();
    auto *settingsBtn = new QPushButton("Settings…", this);
    toolbar->addWidget(settingsBtn);
    connect(settingsBtn, &QPushButton::clicked, this, [this]{
        m_settingsWindow->openPage(SettingsWindow::PageLibrary);
    });
    rootLayout->addLayout(toolbar);

    // ── Transport bar ────────────────────────────────────────────────────────
    m_transportFrame = new QFrame(this);
    m_transportFrame->setFrameShape(QFrame::StyledPanel);
    m_transportFrame->setFixedHeight(54);
    auto *transport = new QHBoxLayout(m_transportFrame);
    transport->setContentsMargins(8, 4, 8, 4);
    transport->setSpacing(10);

    m_playPauseButton = new QPushButton("▶", this);
    m_playPauseButton->setFixedSize(36, 36);
    m_playPauseButton->setToolTip("Play / Pause");

    m_timeLabel = new QLabel("0:00 / 0:00", this);
    m_timeLabel->setFixedWidth(90);
    m_timeLabel->setAlignment(Qt::AlignCenter);

    m_seekBar = new QSlider(Qt::Horizontal, this);
    m_seekBar->setRange(0, 0);
    m_seekBar->setToolTip("Seek");
    m_seekBar->installEventFilter(this);

    auto *volIcon  = new QLabel("🔊", this);
    m_volumeSlider = new QSlider(Qt::Horizontal, this);
    m_volumeSlider->setRange(0, 1000);   // always 0-100% display, regardless of volume/min,max
    m_volumeSlider->setValue(displayPercentToSlider(70.0));
    m_volumeSlider->setFixedWidth(100);
    m_volumeSlider->setToolTip("Volume");

    transport->addWidget(m_playPauseButton);
    transport->addWidget(m_timeLabel);
    transport->addWidget(m_seekBar, 1);
    transport->addWidget(volIcon);
    transport->addWidget(m_volumeSlider);
    rootLayout->addWidget(m_transportFrame);

    // ── Main splitter ────────────────────────────────────────────────────────
    m_mainSplit = new QSplitter(Qt::Vertical, this);
    m_mainSplit->setChildrenCollapsible(false);

    m_topSplit = new QSplitter(Qt::Horizontal, this);
    m_topSplit->setChildrenCollapsible(false);

    m_nowPlayingArt   = new ArtWidget(this);
    m_nowPlayingPanel = makePanel("Now Playing", m_nowPlayingArt, this);
    m_topSplit->addWidget(m_nowPlayingPanel);

    m_artistAlbumSplit = new QSplitter(Qt::Horizontal, this);
    m_artistAlbumSplit->setChildrenCollapsible(false);

    // ── Browser panel ────────────────────────────────────────────────────────
    m_browserWidget = new BrowserWidget(this);
    m_browserWidget->restoreState();
    m_browserWidget->installEventFilter(this);   // Tab-key zone handling
    m_browserContainer = makePanel("Browser", m_browserWidget, this);
    m_artistAlbumSplit->addWidget(m_browserContainer);

    connect(m_browserWidget, &BrowserWidget::fieldsChanged,
            this, &MainWindow::onBrowserFieldsChanged);
    connect(m_browserWidget, &BrowserWidget::selectionChanged,
            this, &MainWindow::onBrowserSelectionChanged);
    m_artistInfoWidget = new ArtistInfoWidget(this);
    m_artistInfoWidget->setVisible(false);

    connect(m_artistInfoWidget, &ArtistInfoWidget::personLinkClicked,
            this, [this](const QString &name){
                m_artistInfoWidget->showPersonPage(name, m_db);
            });


    m_albumScroll = new QScrollArea(this);
    m_albumScroll->setWidgetResizable(true);

    // Outer container pins the grid to top-left regardless of album count
    auto *albumScrollContents = new QWidget();
    m_albumScrollContents = albumScrollContents;
    auto *albumScrollVBox = new QVBoxLayout(albumScrollContents);
    albumScrollVBox->setContentsMargins(0, 0, 0, 0);
    albumScrollVBox->setSpacing(0);

    m_albumGrid = new QWidget();
    m_albumGridLayout = new QGridLayout(m_albumGrid);
    m_albumGridLayout->setSpacing(8);

    // Catch clicks/drags on empty space in the album panel: m_albumGrid
    // covers gaps between buttons (e.g. a half-empty last row), while
    // m_albumScrollContents covers the blank area below the grid.
    m_albumScrollContents->installEventFilter(this);
    m_albumGrid->installEventFilter(this);

    albumScrollVBox->addWidget(m_albumGrid, 0, Qt::AlignTop | Qt::AlignLeft);
    albumScrollVBox->addStretch(1);
    m_albumScroll->setWidget(albumScrollContents);
    m_albumPanel = makePanel("Albums", m_albumScroll, this);

    m_artistInfoWidget = new ArtistInfoWidget(this);
    m_artistInfoWidget->setVisible(false);

    m_albumInfoSplit = new QSplitter(Qt::Vertical, this);
    m_albumInfoSplit->setChildrenCollapsible(false);
    m_albumInfoSplit->addWidget(m_albumPanel);
    m_albumInfoSplit->addWidget(m_artistInfoWidget);
    m_albumInfoSplit->setStretchFactor(0, 3);
    m_albumInfoSplit->setStretchFactor(1, 1);

    m_artistAlbumSplit->addWidget(m_albumInfoSplit);
    m_artistAlbumSplit->setStretchFactor(0, 1);
    m_artistAlbumSplit->setStretchFactor(1, 3);
    m_topSplit->addWidget(m_artistAlbumSplit);

    m_spectrumWidget2 = new SpectrumWidget(this);
    m_spectrumPanel   = makePanel("Spectrum", m_spectrumWidget2, this);
    m_topSplit->addWidget(m_spectrumPanel);
    m_topSplit->setStretchFactor(0, 1);
    m_topSplit->setStretchFactor(1, 3);
    m_topSplit->setStretchFactor(2, 1);
    m_mainSplit->addWidget(m_topSplit);

    m_bottomSplit = new QSplitter(Qt::Horizontal, this);
    m_bottomSplit->setChildrenCollapsible(false);

    m_lyricsWidget = new LyricsWidget(this);
    m_lyricsPanel  = makePanel("Lyrics", m_lyricsWidget, this);
    m_bottomSplit->addWidget(m_lyricsPanel);

    m_playlistView  = new PlaylistWidget(this);
    m_playlistView->installEventFilter(this);   // Tab-key zone handling
    m_playlistPanel = makePanel("Playlist", m_playlistView, this);
    m_bottomSplit->addWidget(m_playlistPanel);
    m_bottomSplit->setStretchFactor(0, 1);
    m_bottomSplit->setStretchFactor(1, 2);

    m_mainSplit->addWidget(m_bottomSplit);
    m_mainSplit->setStretchFactor(0, 1);
    m_mainSplit->setStretchFactor(1, 1);
    rootLayout->addWidget(m_mainSplit, 1);

    // Spectrum analyser → widget
    connect(m_spectrumAnalyzer, &SpectrumAnalyzer::spectrumReady,
            m_spectrumWidget2,  &SpectrumWidget::onSpectrumReady);

    // ── Default transparent panel style ─────────────────────────────────────
    QString defaultPanelStyle =
        "QFrame { background-color: rgba(0,0,0,0.45); border-radius: 6px; }"
        "QLabel { color: #ccc; background: transparent; }"
        "QListWidget { background: transparent; color: #ccc; }"
        "QScrollArea { background: transparent; }"
        "QScrollBar:vertical { background: transparent; width: 6px; margin: 0; border-radius: 3px; }"
        "QScrollBar::handle:vertical { background: rgba(255,255,255,0.25); border-radius: 3px; min-height: 24px; }"
        "QScrollBar::handle:vertical:hover { background: rgba(255,255,255,0.4); }"
        "QScrollBar::add-line:vertical, QScrollBar::sub-line:vertical { height: 0; }"
        "QScrollBar::add-page:vertical, QScrollBar::sub-page:vertical { background: transparent; }"
        "QScrollBar:horizontal { background: transparent; height: 6px; margin: 0; border-radius: 3px; }"
        "QScrollBar::handle:horizontal { background: rgba(255,255,255,0.25); border-radius: 3px; min-width: 24px; }"
        "QScrollBar::handle:horizontal:hover { background: rgba(255,255,255,0.4); }"
        "QScrollBar::add-line:horizontal, QScrollBar::sub-line:horizontal { width: 0; }"
        "QScrollBar::add-page:horizontal, QScrollBar::sub-page:horizontal { background: transparent; }";
    m_nowPlayingPanel->setStyleSheet(defaultPanelStyle);
    m_browserContainer->setStyleSheet(defaultPanelStyle);
    m_albumPanel->setStyleSheet(defaultPanelStyle);
    m_spectrumPanel->setStyleSheet(defaultPanelStyle);
    m_lyricsPanel->setStyleSheet(defaultPanelStyle);
    m_playlistPanel->setStyleSheet(defaultPanelStyle);
    m_albumScroll->setStyleSheet("background: transparent;");
    m_albumScroll->viewport()->setStyleSheet("background: transparent;");
    albumScrollContents->setStyleSheet("background: transparent;");
    m_albumGrid->setStyleSheet("background: transparent;");

    // ── Connections ──────────────────────────────────────────────────────────
    // (browser pane connections are wired in connectPane(); nothing needed here)
    connect(m_playPauseButton, &QPushButton::clicked,         this, &MainWindow::onPlayPauseClicked);
    connect(m_volumeSlider, &QSlider::valueChanged, this, &MainWindow::onVolumeChanged);

    connect(m_volumeSlider, &QSlider::sliderPressed,  this, [this]{ m_volumeSliderBeingDragged = true; });
    connect(m_volumeSlider, &QSlider::sliderReleased, this, [this]{ m_volumeSliderBeingDragged = false; });

    m_volumeSyncTimer = new QTimer(this);
    connect(m_volumeSyncTimer, &QTimer::timeout, this, &MainWindow::pollExternalVolume);
    m_volumeSyncTimer->start(kVolumeSyncIdleMs);
    m_lastExternalVolumeActivity.start();

    applyVolumeRange();

    connect(m_playlistView, &PlaylistWidget::trackDoubleClicked,
            this, &MainWindow::onTrackDoubleClicked);

    connect(m_playlistView, &PlaylistWidget::albumDroppedAt,
            this, [this](int albumId, int atTrackIndex) {
                int activeId = m_selectedVariant.value(albumId, albumId);
                QList<PlaylistEntry> entries = albumEntries(activeId);
                m_playlistView->insertEntries(entries, atTrackIndex);
                m_gst->setPlaylist(m_playlistView->filePaths());
                startTagLoading();
            });

    connect(m_playlistView, &PlaylistWidget::albumsDroppedAt,
            this, [this](QList<int> albumIds, int atTrackIndex) {
                QList<PlaylistEntry> entries;
                for (int albumId : albumIds) {
                    int activeId = m_selectedVariant.value(albumId, albumId);
                    entries << albumEntries(activeId);
                }
                m_playlistView->insertEntries(entries, atTrackIndex);
                m_gst->setPlaylist(m_playlistView->filePaths());
                startTagLoading();
            });

    connect(m_playlistView, &PlaylistWidget::settingsRequested, this, [this]{
        m_settingsWindow->openPage(SettingsWindow::PagePlaylist);
    });

    connect(m_playlistView, &PlaylistWidget::entriesChanged, this, [this]{
        m_gst->setPlaylist(m_playlistView->filePaths());
        updatePlaylistTotalDuration();
        updateSelectionPlaytimeLabel();
    });

    connect(m_playlistView, &QTreeWidget::itemSelectionChanged,
            this, &MainWindow::updateSelectionPlaytimeLabel);

    connect(m_spectrumWidget2, &SpectrumWidget::settingsRequested, this, [this]{
        m_settingsWindow->openPage(SettingsWindow::PageSpectrum);
    });

    connect(m_seekBar, &QSlider::sliderReleased, this, [this]{
        m_seekBarBeingDragged = false;
        m_gst->seek(m_seekBar->value());
    });

    m_settingsWindow = new SettingsWindow(this);
    m_settingsWindow->setSpectrumWidget(m_spectrumWidget2);
    m_settingsWindow->setGstPlayer(m_gst);
    m_settingsWindow->setAttribute(Qt::WA_DeleteOnClose, false);

    auto applyPerformanceSettings = [this]{
        QSettings s("MusicPlayer", "musicplayer");
        bool bgEnabled = s.value("background/animationsEnabled", true).toBool();
        bool specEnabled = s.value("spectrum/animationsEnabled", true).toBool();
        QString bgMode = s.value("background/stopMode", "minimized").toString();
        QString specMode = s.value("spectrum/stopMode", "minimized").toString();

        m_bgWidget->setAnimationsEnabled(bgEnabled);
        m_bgWidget->setStopMode(bgMode == "notExposed"
                                    ? BalatroBgWidget::StopMode::NotExposed : BalatroBgWidget::StopMode::Minimized);

        m_spectrumAnalyzer->setEnabled(specEnabled);
        m_spectrumWidget2->setAnimationsEnabled(specEnabled);
        m_spectrumWidget2->setStopMode(specMode == "notExposed"
                                           ? SpectrumWidget::StopMode::NotExposed : SpectrumWidget::StopMode::Minimized);
    };
    applyPerformanceSettings();
    connect(m_settingsWindow, &SettingsWindow::performanceSettingsChanged,
            this, applyPerformanceSettings);

    connect(m_settingsWindow, &SettingsWindow::volumeSettingsChanged,
            this, &MainWindow::applyVolumeRange);

    connect(m_settingsWindow, &SettingsWindow::replayGainSettingsChanged,
            this, &MainWindow::updateReplayGain);

    connect(m_settingsWindow, &SettingsWindow::statusBarSettingsChanged,
            this, [this]{
                QSettings s("MusicPlayer", "musicplayer");
                statusBar()->setVisible(s.value("statusbar/visible", true).toBool());
            });

    connect(m_settingsWindow, &SettingsWindow::playlistSettingsChanged,
            m_playlistView, &PlaylistWidget::applySettings);

    connect(m_settingsWindow, &SettingsWindow::colourSettingsChanged,
            this, [this]{
                if (!m_currentArtPixmap.isNull())
                    extractColorPalette(m_currentArtPixmap);
            });

    connect(m_gst, &GstPlayer::positionChanged,
            m_lyricsWidget, &LyricsWidget::setPosition, Qt::QueuedConnection);

    connect(m_gst, &GstPlayer::pcmAvailable,
            m_spectrumAnalyzer, &SpectrumAnalyzer::onPcmAvailable,
            Qt::QueuedConnection);

    setupStatusBar();
    restoreLayout();
}

// ---------------------------------------------------------------------------
void MainWindow::loadArtists()
{
    refreshBrowserData();
}


// ---------------------------------------------------------------------------
void MainWindow::loadAlbumCovers(const QList<Database::AlbumGroup> &groups)
{
    while (QLayoutItem *item = m_albumGridLayout->takeAt(0)) {
        delete item->widget();
        delete item;
    }
    m_albumButtons.clear();
    m_albumButtonOrder.clear();
    m_albumYearLabels.clear();
    m_albumTitleLabels.clear();
    m_albumVariants.clear();
    m_selectedVariant.clear();
    m_selectedAlbumIds.clear();

    int row = 0, col = 0;
    QList<QPair<int, QString>> toLoad;

    for (const Database::AlbumGroup &group : groups) {
        // The tile's identity (id/art/title/year) comes from defaultVariant,
        // not primary — primary only decided this group's position in
        // 'groups', which Database has already applied before we get here.
        // Position and "what's shown" are otherwise fully independent.
        const Album &display = group.defaultVariant;

        // Store variants (even if only one — simplifies click handling)
        m_albumVariants[display.id] = group.variants;
        m_selectedVariant[display.id] = display.id;  // starts on the configured default; right-click can override

        auto *cell = new QWidget(m_albumGrid);
        auto *vbox = new QVBoxLayout(cell);
        vbox->setContentsMargins(4, 4, 4, 4);
        vbox->setSpacing(4);

        auto *artButton = new QPushButton(cell);
        artButton->setFixedSize(120, 120);
        artButton->setFlat(true);
        artButton->setText("♪");
        artButton->setProperty("albumId", display.id);
        artButton->setProperty("hasVariants", group.variants.size() > 1);
        artButton->setProperty("selected", false);
        artButton->setStyleSheet(kAlbumButtonStyleSheet);
        // ClickFocus, not StrongFocus: still focusable by mouse click and by
        // our own setFocus() calls (arrow keys, type-ahead, Tab redirection),
        // but excluded from Qt's automatic Tab/Backtab traversal so Tab can't
        // walk through albums one button at a time.
        artButton->setFocusPolicy(Qt::ClickFocus);
        artButton->installEventFilter(this);

        QObject::connect(artButton, &QPushButton::clicked,
                         this, &MainWindow::onAlbumClicked);
        m_albumButtons[display.id] = artButton;
        m_albumButtonOrder << artButton;

        if (!display.artPath.isEmpty())
            toLoad.append({display.id, display.artPath});

        // Show a small "v" badge in the title if variants exist
        QString displayTitle = display.title;

        auto *titleLabel = new QLabel(displayTitle, cell);
        titleLabel->setAlignment(Qt::AlignCenter);
        titleLabel->setWordWrap(true);
        titleLabel->setFixedWidth(120);
        m_albumTitleLabels[display.id] = titleLabel;

        auto *yearLabel = new QLabel(display.year ? QString::number(display.year) : "", cell);
        yearLabel->setAlignment(Qt::AlignCenter);
        yearLabel->setStyleSheet("color:#888; font-size:11px;");
        m_albumYearLabels[display.id] = yearLabel;

        // Small variant indicator
        if (group.variants.size() > 1) {
            auto *variantLabel = new QLabel("⊕ versions", cell);
            variantLabel->setAlignment(Qt::AlignCenter);
            variantLabel->setStyleSheet("color:#666; font-size:10px;");
            vbox->addWidget(artButton);
            vbox->addWidget(titleLabel);
            vbox->addWidget(yearLabel);
            vbox->addWidget(variantLabel);
        } else {
            vbox->addWidget(artButton);
            vbox->addWidget(titleLabel);
            vbox->addWidget(yearLabel);
        }

        static_cast<QGridLayout*>(m_albumGridLayout)->addWidget(cell, row, col);
        if (++col >= kAlbumGridCols) { col = 0; ++row; }
    }

    if (!toLoad.isEmpty()) {
        QMetaObject::invokeMethod(m_coverLoader, [this, toLoad]{
            m_coverLoader->loadCovers(toLoad);
        });
    }
}
// ---------------------------------------------------------------------------
// Helper: highlight the selected album button and clear the previous one.
void MainWindow::selectAlbumButton(int albumId)
{
    setAlbumSelection({albumId});
}

// Borders every button whose id is in `ids`, un-borders whatever was
// selected but isn't anymore, and replaces m_selectedAlbumIds with `ids`.
// selectAlbumButton() and clearAlbumSelection() are thin wrappers over this.
void MainWindow::setAlbumSelection(const QSet<int> &ids)
{
    for (int id : m_selectedAlbumIds) {
        if (ids.contains(id)) continue;
        auto it = m_albumButtons.find(id);
        if (it == m_albumButtons.end()) continue;
        QPushButton *btn = it.value();
        btn->setProperty("selected", false);
        btn->style()->unpolish(btn);
        btn->style()->polish(btn);
    }
    for (int id : ids) {
        auto it = m_albumButtons.find(id);
        if (it == m_albumButtons.end()) continue;
        QPushButton *btn = it.value();
        btn->setProperty("selected", true);
        btn->style()->unpolish(btn);
        btn->style()->polish(btn);
    }
    m_selectedAlbumIds = ids;
}

void MainWindow::clearAlbumSelection()
{
    setAlbumSelection({});
}

// ---------------------------------------------------------------------------
// Returns the album button that should receive focus when Tab-ing into the
// albums zone: the currently selected album if one exists, else the first
// button in the grid. Used by both the browser→albums and playlist→albums
// transitions so re-entering the zone lands somewhere sensible.
QPushButton *MainWindow::albumZoneEntryButton() const
{
    if (!m_selectedAlbumIds.isEmpty()) {
        auto it = m_albumButtons.find(*m_selectedAlbumIds.constBegin());
        if (it != m_albumButtons.end())
            return it.value();
    }
    return m_albumButtonOrder.isEmpty() ? nullptr : m_albumButtonOrder.first();
}

// ---------------------------------------------------------------------------
// Enter-key dispatch for a focused album button. Mirrors click/double-click
// behaviour but configurable via Settings → Library → Keyboard navigation.
void MainWindow::performAlbumEnterAction(QPushButton *btn)
{
    QSettings s("MusicPlayer", "musicplayer");
    QString action = s.value("browser/enterAction", "playAndLoad").toString();

    if (action == "playAndLoad") {
        onAlbumDoubleClicked(btn);   // takes the button directly, doesn't rely on sender()
        return;
    }

    int primaryId = btn->property("albumId").toInt();
    selectAlbumButton(primaryId);
    int activeId = m_selectedVariant.value(primaryId, primaryId);
    QList<PlaylistEntry> entries = albumEntries(activeId);

    if (action == "append") {
        m_playlistView->insertEntries(entries, -1);   // -1 = append at end
        m_gst->setPlaylist(m_playlistView->filePaths());
        startTagLoading();
        return;
    }

    // "loadOnly" — same as a single click: load into the playlist, don't play.
    m_playlistView->setEntries(entries);
    m_gst->setPlaylist(m_playlistView->filePaths());
    startTagLoading();

    if (m_artistInfoWidget->isVisible()) {
        int year = m_db->albumById(activeId).year;
        m_artistInfoWidget->filterToYear(year);
    }
}

// ---------------------------------------------------------------------------
// Helper: build PlaylistEntry list for an album without touching the widget.
QList<PlaylistEntry> MainWindow::albumEntries(int albumId)
{
    Album album = m_db->albumById(albumId);
    QString artistName = m_db->artistById(album.artistId).name;

    QList<PlaylistEntry> entries;
    for (const Track &t : m_db->tracksByAlbum(albumId)) {
        PlaylistEntry e;
        e.filePath    = t.filePath;
        e.artPath     = album.artPath;
        e.title       = t.title;
        e.artist      = artistName;
        e.album       = album.title;
        e.genre       = album.genre;
        e.trackNumber = t.trackNumber;
        e.discNumber  = t.discNumber;
        e.durationMs  = t.durationMs;
        e.year        = album.year;
        e.playCount   = t.playCount;
        e.rgTrackGain    = t.rgTrackGain;
        e.rgTrackPeak    = t.rgTrackPeak;
        e.hasRgTrackGain = t.hasRgTrackGain;
        e.rgAlbumGain    = album.rgAlbumGain;
        e.rgAlbumPeak    = album.rgAlbumPeak;
        e.hasRgAlbumGain = album.hasRgAlbumGain;
        entries << e;
    }
    return entries;
}

// ---------------------------------------------------------------------------
// Browser panel
// ---------------------------------------------------------------------------

// Re-query distinct combinations for the current active fields and
// hand the result to the browser widget.

void MainWindow::refreshBrowserData()
{
    QStringList keys;
    for (BrowserWidget::Field f : m_browserWidget->activeFields())
        keys << BrowserWidget::fieldName(f);
    m_browserWidget->populate(m_db->getDistinctCombinations(keys));
}

// Called when the user changes which fields are active via the menu.
void MainWindow::onBrowserFieldsChanged()
{
    refreshBrowserData();
}

// Called when the user clicks a row in the browser.
void MainWindow::onBrowserSelectionChanged(QMap<BrowserWidget::Field, QString> fieldValues,
                                           int summaryId)
{

    QStringList suffixes           = loadVariantSuffixes();
    bool        preferFirstRelease = loadPreferFirstRelease();
    bool        preferFirstDefault = loadPreferFirstDefault();

    if (summaryId == 0 || (summaryId < 0 && fieldValues.isEmpty())) {
        loadAlbumCovers(m_db->albumGroupsByArtist(-1, suffixes, preferFirstRelease, preferFirstDefault));
        m_artistInfoWidget->setVisible(false);
        return;
    }
    if (summaryId == 1) {
        loadAlbumCovers(m_db->albumGroupsRecentlyAdded(suffixes, preferFirstRelease, preferFirstDefault));
        m_artistInfoWidget->setVisible(false);
        return;
    }
    if (summaryId == 2) {
        loadAlbumCovers(m_db->albumGroupsRecentlyReleased(suffixes, preferFirstRelease, preferFirstDefault));
        m_artistInfoWidget->setVisible(false);
        return;
    }

    QMap<QString, QString> dbMap;
    for (auto it = fieldValues.constBegin(); it != fieldValues.constEnd(); ++it)
        dbMap[BrowserWidget::fieldName(it.key())] = it.value();

    loadAlbumCovers(m_db->albumGroupsByFieldSelection(dbMap, suffixes, preferFirstRelease, preferFirstDefault));

    // Show band info panel only when browsing by album artist
    QString artistName = fieldValues.value(BrowserWidget::Field::AlbumArtist);
    if (!artistName.isEmpty()) {
        // Find the artist id
        QList<Artist> all = m_db->allArtists();
        int artistId = -1;
        for (const Artist &a : all)
            if (a.name == artistName) { artistId = a.id; break; }

        if (artistId > 0 && m_artistInfoWidget->hasBandInfo(artistId, m_db)) {
            m_artistInfoWidget->showBandPage(artistId, m_db);
            m_artistInfoWidget->setVisible(true);
        } else {
            m_artistInfoWidget->setVisible(false);
        }
    } else {
        m_artistInfoWidget->setVisible(false);
    }

}

// ---------------------------------------------------------------------------
// Single click: select the album visually and load it into the playlist.
// Does NOT start playback.
void MainWindow::onAlbumClicked()
{
    if (m_dragInProgress) return;
    QPushButton *btn = qobject_cast<QPushButton *>(sender());
    if (!btn) return;
    int primaryId = btn->property("albumId").toInt();

    selectAlbumButton(primaryId);

    // Use selected variant (defaults to primary)
    int activeId = m_selectedVariant.value(primaryId, primaryId);
    QList<PlaylistEntry> entries = albumEntries(activeId);
    m_playlistView->setEntries(entries);
    m_gst->setPlaylist(m_playlistView->filePaths());
    startTagLoading();

    if (m_artistInfoWidget->isVisible()) {
        int year = m_db->albumById(activeId).year;
        m_artistInfoWidget->filterToYear(year);
    }
}

// Double click: load album and start playing.
// Double click: load selected album variant and start playing.
void MainWindow::onAlbumDoubleClicked(QPushButton *btn)
{
    int primaryId = btn->property("albumId").toInt();
    selectAlbumButton(primaryId);

    // Look up the active variant (defaults to the primary ID if not modified by right-click)
    int activeId = m_selectedVariant.value(primaryId, primaryId);

    QList<PlaylistEntry> entries = albumEntries(activeId);
    m_playlistView->setEntries(entries);
    m_gst->setPlaylist(m_playlistView->filePaths());
    startTagLoading();

    if (!entries.isEmpty())
        playTrack(entries.first().filePath);
}

// ---------------------------------------------------------------------------
void MainWindow::onTrackDoubleClicked(const QString &filePath, int gstIndex)
{
    m_currentPlaylistRow = gstIndex;
    playTrack(filePath);
}

// ---------------------------------------------------------------------------
void MainWindow::onTrackChanged(int index)
{
    m_currentPlaylistRow = index;
    m_playlistView->setCurrentRow(index);
    m_seekBar->setRange(0, 0);
    m_seekBar->setValue(0);
    m_timeLabel->setText("0:00 / 0:00");
    updateReplayGain();

    const PlaylistEntry *e = m_playlistView->entryForItem(m_playlistView->currentItem());
    if (e) {
        updateNowPlayingFormatLabel(e->filePath);

        if (!e->artPath.isEmpty()) {
            QString artPath = e->artPath;
            QtConcurrent::run([this, artPath]() {
                QImage img(artPath);
                if (img.isNull()) return;
                QMetaObject::invokeMethod(this, [this, img]() {
                    QPixmap px = QPixmap::fromImage(img);
                    m_nowPlayingArt->setPixmap(px);
                    extractColorPalette(px);
                }, Qt::QueuedConnection);
            });
        }
        QString trackPath = e->filePath;
        m_lyricsWidget->showNoLyrics();
        QMetaObject::invokeMethod(m_lyricsLoader, [this, trackPath]{
            m_lyricsLoader->load(trackPath);
        });
    }
}

// ---------------------------------------------------------------------------
void MainWindow::onPlayPauseClicked()
{
    if (m_gst->isPlaying()) {
        m_gst->pause();
        m_playPauseButton->setText("▶");
    } else if (m_currentPlaylistRow >= 0) {
        m_gst->play();
        m_playPauseButton->setText("⏸");
    } else {
        QStringList paths = m_playlistView->filePaths();
        if (!paths.isEmpty())
            playTrack(paths.first());
    }
}

void MainWindow::onDurationChanged(qint64 duration)
{
    m_seekBar->setRange(0, static_cast<int>(duration));
}

void MainWindow::onPositionChanged(qint64 position)
{
    if (!m_seekBarBeingDragged) {
        qint64 dur = m_gst->duration();
        if (dur > 0 && m_seekBar->maximum() != static_cast<int>(dur))
            m_seekBar->setRange(0, static_cast<int>(dur));
        if (m_seekBar->maximum() > 0)
            m_seekBar->setValue(static_cast<int>(position));
        m_timeLabel->setText(formatMs(position) + " / " + formatMs(dur));
        if (m_statusTimeLabel) {
            m_statusTimeLabel->setText(formatMs(position) + " / " + formatMs(dur) +
                                       " (" + formatMs(m_playlistTotalDurationMs) + ")");
        }
    }
}

void MainWindow::applyVolumeRange()
{
    double rawNow = m_gst->volume();

    QSettings s("MusicPlayer", "musicplayer");
    double min = s.value("volume/min", 0.0).toDouble();
    double max = s.value("volume/max", 100.0).toDouble();
    if (min > max) std::swap(min, max);

    double clampedRaw = qBound(min, rawNow, max);

    m_settingVolumeProgrammatically = true;
    m_volumeSlider->setValue(displayPercentToSlider(rawToDisplayVolume(clampedRaw)));
    m_settingVolumeProgrammatically = false;

    if (!qFuzzyCompare(clampedRaw, rawNow))
        m_gst->setVolume(clampedRaw);
}


// ---------------------------------------------------------------------------
void MainWindow::onScanClicked()
{
    QString dir = QFileDialog::getExistingDirectory(
        this, "Choose Music Folder",
        QStandardPaths::writableLocation(QStandardPaths::MusicLocation));
    if (dir.isEmpty()) return;
    m_scanButton->setEnabled(false);
    m_statusLabel->setText("Scanning…");
    QMetaObject::invokeMethod(m_scanner, [this, dir]() {
        m_scanner->scan({dir});
    });
}

void MainWindow::onFileScanned(const QString &path)
{
    m_settingsWindow->setScanProgress("Scanning: " + path.section('/', -1));
}

void MainWindow::onScanFinished(int added, int updated)
{
    loadArtists();
    m_settingsWindow->setScanStatus(
        QString("Last scan: %1 added, %2 updated").arg(added).arg(updated));
}

void MainWindow::onRefreshClicked()
{
    loadArtists();
    m_statusLabel->setText("Library refreshed.");
}

// ---------------------------------------------------------------------------
void MainWindow::extractColorPalette(const QPixmap &pixmap)
{
    m_currentArtPixmap = pixmap;
    if (pixmap.isNull()) return;

    QImage image = pixmap.toImage().convertToFormat(QImage::Format_ARGB32);

    QFuture<QHash<QString, QColor>> future = QtConcurrent::run([image]() {
        QElapsedTimer t; t.start();
        auto result = PaletteGenerator::generateSwatches(image, 12);
        fprintf(stderr, "Palette took %lld ms\n", t.elapsed());
        fflush(stderr);
        return result;
    });
    auto *watcher = new QFutureWatcher<QHash<QString, QColor>>(this);
    connect(watcher, &QFutureWatcher<QHash<QString, QColor>>::finished, this, [this, watcher]() {
        onPaletteReady(watcher->result());
        watcher->deleteLater();
    });
    watcher->setFuture(future);
}
void MainWindow::onPaletteReady(const QHash<QString, QColor> &swatchMap)
{
    QHash<QString, QString> themeMap = SettingsWindow::loadThemeMap();
    auto colorFor = [&](const QString &uiKey) -> QColor {
        return swatchMap.value(themeMap.value(uiKey, "DarkMuted"), QColor("#333"));
    };

    QColor elementColor  = colorFor("elements");
    QColor transportBg   = colorFor("transport");
    QColor seekbarColor  = colorFor("seekbar");
    QColor buttonColor   = colorFor("buttons");
    QColor spectrumColor = colorFor("spectrum");

    QString panelStyle = QString(
                             "QFrame { background-color: rgba(0,0,0,0.45); border-radius: 6px; }"
                             "QLabel { color: %1; background: transparent; }"
                             "QListWidget { background: transparent; color: %1; }"
                             "QScrollArea { background: transparent; }"
                             "QScrollBar:vertical { background: transparent; width: 6px; margin: 0; border-radius: 3px; }"
                             "QScrollBar::handle:vertical { background: %2; border-radius: 3px; min-height: 24px; }"
                             "QScrollBar::handle:vertical:hover { background: %3; }"
                             "QScrollBar::add-line:vertical, QScrollBar::sub-line:vertical { height: 0; }"
                             "QScrollBar::add-page:vertical, QScrollBar::sub-page:vertical { background: transparent; }"
                             ).arg(elementColor.name(), seekbarColor.name(), seekbarColor.lighter(130).name());

    m_nowPlayingPanel->setStyleSheet(panelStyle);
    m_browserContainer->setStyleSheet(panelStyle);
    m_albumPanel->setStyleSheet(panelStyle);

    m_spectrumPanel->setStyleSheet(panelStyle);
    m_lyricsPanel->setStyleSheet(panelStyle);
    m_playlistPanel->setStyleSheet(panelStyle);

    m_spectrumWidget2->setColors(spectrumColor, spectrumColor.lighter(160));

    m_transportFrame->setStyleSheet(
        QString("QFrame { background-color: %1; border-radius: 4px; }").arg(transportBg.name()));

    m_playPauseButton->setStyleSheet(
        QString("QPushButton { background-color: %1; color: white; border: none; border-radius: 4px; }"
                "QPushButton:hover { background-color: %2; }")
            .arg(buttonColor.name(), buttonColor.lighter(120).name()));

    QString sliderStyle = QString(
                              "QSlider::groove:horizontal { background: %1; border-radius: 2px; }"
                              "QSlider::handle:horizontal { background: %2; width: 14px; margin: -4px 0; border-radius: 7px; }"
                              ).arg(seekbarColor.darker(150).name(), seekbarColor.name());
    m_seekBar->setStyleSheet(sliderStyle);
    m_volumeSlider->setStyleSheet(sliderStyle);

    m_albumScroll->viewport()->setStyleSheet("background: transparent;");
    m_albumGrid->setStyleSheet("background: transparent;");

    m_settingsWindow->updateSwatches(swatchMap);
    m_bgWidget->setColors(
        swatchMap.value("DarkVibrant"),
        swatchMap.value("Vibrant"),
        swatchMap.value("DarkMuted"));


}

void MainWindow::rebuildGstPlaylist() {}  // unused stub

void MainWindow::saveLayout()
{
    QSettings s("MusicPlayer", "musicplayer");
    s.setValue("geometry",         saveGeometry());
    s.setValue("m_mainSplit",        m_mainSplit->saveState());
    s.setValue("volume", m_gst->volume());
    s.setValue("topSplit",         m_topSplit->saveState());
    s.setValue("bottomSplit",      m_bottomSplit->saveState());
    s.setValue("artistAlbumSplit", m_artistAlbumSplit->saveState());
    s.setValue("albumInfoSplit", m_albumInfoSplit->saveState());
    m_browserWidget->saveState();
}

void MainWindow::restoreLayout()
{
    QSettings s("MusicPlayer", "musicplayer");
    if (s.contains("geometry"))
        restoreGeometry(s.value("geometry").toByteArray());
    else
        resize(1400, 900);
    if (s.contains("m_mainSplit"))        m_mainSplit->restoreState(s.value("m_mainSplit").toByteArray());
    if (s.contains("topSplit"))         m_topSplit->restoreState(s.value("topSplit").toByteArray());
    if (s.contains("bottomSplit"))      m_bottomSplit->restoreState(s.value("bottomSplit").toByteArray());
    if (s.contains("artistAlbumSplit")) m_artistAlbumSplit->restoreState(s.value("artistAlbumSplit").toByteArray());
    if (s.contains("albumInfoSplit"))
        m_albumInfoSplit->restoreState(s.value("albumInfoSplit").toByteArray());
    else
        m_albumInfoSplit->setSizes({800, 200});  // default: info panel small at bottom

    if (s.contains("volume")) {
        double min = s.value("volume/min", 0.0).toDouble();
        double max = s.value("volume/max", 100.0).toDouble();
        if (min > max) std::swap(min, max);
        double raw = qBound(min, s.value("volume").toDouble(), max);
        double display = (max - min) > 0.0001
                             ? qBound(0.0, (raw - min) / (max - min) * 100.0, 100.0)
                             : 0.0;

        m_settingVolumeProgrammatically = true;
        m_volumeSlider->setValue(displayPercentToSlider(display));
        m_settingVolumeProgrammatically = false;
        m_gst->setVolume(raw);
    }
}

void MainWindow::closeEvent(QCloseEvent *event)
{
    saveLayout();
    QMainWindow::closeEvent(event);
}

// ---------------------------------------------------------------------------
bool MainWindow::eventFilter(QObject *watched, QEvent *event)
{
    // ── Seek bar ────────────────────────────────────────────────────────────
    if (watched == m_seekBar) {
        if (event->type() == QEvent::MouseButtonPress) {
            QMouseEvent *me = static_cast<QMouseEvent*>(event);
            if (me->button() == Qt::LeftButton) {
                double ratio = static_cast<double>(me->x()) / m_seekBar->width();
                int value = m_seekBar->minimum() +
                            ratio * (m_seekBar->maximum() - m_seekBar->minimum());
                m_seekBarBeingDragged = true;
                m_seekBar->setValue(value);
                return false;
            }
        }
        if (event->type() == QEvent::MouseButtonRelease) {
            m_seekBarBeingDragged = false;
            m_gst->seek(m_seekBar->value());
            return false;
        }
    }

    // ── Tab-zone handling: Browser → Albums → Tracks ──────────────────────────
    if (watched == m_browserWidget && event->type() == QEvent::KeyPress) {
        auto *ke = static_cast<QKeyEvent*>(event);
        if (ke->key() == Qt::Key_Tab) {
            QPushButton *entry = albumZoneEntryButton();
            if (entry) {
                entry->setFocus(Qt::TabFocusReason);
                m_albumScroll->ensureWidgetVisible(entry);
            }
            return true;
        }
    }

    if (watched == m_playlistView && event->type() == QEvent::KeyPress) {
        auto *ke = static_cast<QKeyEvent*>(event);
        if (ke->key() == Qt::Key_Backtab) {
            QPushButton *entry = albumZoneEntryButton();
            if (entry) {
                entry->setFocus(Qt::BacktabFocusReason);
                m_albumScroll->ensureWidgetVisible(entry);
            }
            return true;
        }
    }

    // ── Empty space in the album panel: click clears selection, drag does
    //    rubber-band multi-select ───────────────────────────────────────────
    if (watched == m_albumScrollContents || watched == m_albumGrid) {
        auto toContentsPos = [this, watched](const QPoint &p) {
            if (watched == m_albumScrollContents) return p;
            return m_albumGrid->mapTo(m_albumScrollContents, p);
        };

        if (event->type() == QEvent::MouseButtonPress) {
            QMouseEvent *me = static_cast<QMouseEvent*>(event);
            if (me->button() == Qt::LeftButton) {
                m_albumRubberBandOrigin  = toContentsPos(me->pos());
                m_albumRubberBandPending = true;
                m_albumRubberBandActive  = false;
            }
            return false;
        }

        if (event->type() == QEvent::MouseMove) {
            QMouseEvent *me = static_cast<QMouseEvent*>(event);
            if (m_albumRubberBandPending && (me->buttons() & Qt::LeftButton)) {
                QPoint pos = toContentsPos(me->pos());
                if (!m_albumRubberBandActive &&
                    (pos - m_albumRubberBandOrigin).manhattanLength()
                        >= QApplication::startDragDistance())
                {
                    m_albumRubberBandActive = true;
                    if (!m_albumRubberBand)
                        m_albumRubberBand = new QRubberBand(QRubberBand::Rectangle, m_albumScrollContents);
                    m_albumRubberBand->show();
                    m_albumRubberBand->raise();
                }
                if (m_albumRubberBandActive) {
                    m_albumRubberBand->setGeometry(
                        QRect(m_albumRubberBandOrigin, pos).normalized());
                }
            }
            return false;
        }

        if (event->type() == QEvent::MouseButtonRelease) {
            QMouseEvent *me = static_cast<QMouseEvent*>(event);
            if (me->button() == Qt::LeftButton) {
                if (m_albumRubberBandActive) {
                    QRect finalRect = m_albumRubberBand->geometry();
                    m_albumRubberBand->hide();

                    QSet<int> hit;
                    for (QPushButton *b : m_albumButtonOrder) {
                        QRect r(b->mapTo(m_albumScrollContents, QPoint(0, 0)), b->size());
                        if (r.intersects(finalRect))
                            hit.insert(b->property("albumId").toInt());
                    }
                    setAlbumSelection(hit);
                } else if (m_albumRubberBandPending) {
                    clearAlbumSelection();   // plain click on empty space
                }
            }
            m_albumRubberBandPending = false;
            m_albumRubberBandActive  = false;
            return false;
        }
    }

    // ── Album buttons ────────────────────────────────────────────────────────
    QPushButton *btn = qobject_cast<QPushButton *>(watched);
    if (btn && btn->property("albumId").isValid()) {
        const int albumId = btn->property("albumId").toInt();

        if (event->type() == QEvent::KeyPress) {
            auto *ke = static_cast<QKeyEvent*>(event);
            int idx = m_albumButtonOrder.indexOf(btn);
            if (idx < 0) return false;

            auto focusButton = [this](QPushButton *target) {
                target->setFocus(Qt::OtherFocusReason);
                m_albumScroll->ensureWidgetVisible(target);
            };

            switch (ke->key()) {
            case Qt::Key_Left:
                if (idx % kAlbumGridCols > 0)
                    focusButton(m_albumButtonOrder[idx - 1]);
                return true;
            case Qt::Key_Right:
                if (idx % kAlbumGridCols < kAlbumGridCols - 1 && idx + 1 < m_albumButtonOrder.size())
                    focusButton(m_albumButtonOrder[idx + 1]);
                return true;
            case Qt::Key_Up:
                if (idx - kAlbumGridCols >= 0)
                    focusButton(m_albumButtonOrder[idx - kAlbumGridCols]);
                return true;
            case Qt::Key_Down:
                if (idx + kAlbumGridCols < m_albumButtonOrder.size())
                    focusButton(m_albumButtonOrder[idx + kAlbumGridCols]);
                return true;
            case Qt::Key_Return:
            case Qt::Key_Enter:
                performAlbumEnterAction(btn);
                return true;
            case Qt::Key_Tab:
                // Albums are one Tab-stop, not one-per-button — exit straight
                // to the playlist regardless of which button currently has focus.
                m_playlistView->setFocus(Qt::TabFocusReason);
                return true;
            case Qt::Key_Backtab:
                m_browserWidget->setFocus(Qt::BacktabFocusReason);
                return true;
            default: {
                QString text = ke->text();
                if (text.isEmpty() || !text.at(0).isPrint())
                    return false;

                if (m_albumTypeaheadTimer.isValid() && m_albumTypeaheadTimer.elapsed() < 1000)
                    m_albumTypeaheadBuffer += text;
                else
                    m_albumTypeaheadBuffer = text;
                m_albumTypeaheadTimer.restart();

                QString needle = m_albumTypeaheadBuffer.toLower();
                for (int offset = 1; offset <= m_albumButtonOrder.size(); ++offset) {
                    int cand = (idx + offset) % m_albumButtonOrder.size();
                    int candId = m_albumButtonOrder[cand]->property("albumId").toInt();
                    auto labelIt = m_albumTitleLabels.find(candId);
                    if (labelIt != m_albumTitleLabels.end() &&
                        labelIt.value()->text().toLower().startsWith(needle)) {
                        focusButton(m_albumButtonOrder[cand]);
                        break;
                    }
                }
                return true;
            }
            }
        }

        if (event->type() == QEvent::MouseButtonPress) {
            QMouseEvent *me = static_cast<QMouseEvent*>(event);
            if (me->button() == Qt::LeftButton) {
                m_dragStartPos  = me->pos();
                m_dragAlbumId   = albumId;
                m_dragInProgress = false;
                QMetaObject::invokeMethod(this, [this, albumId]{
                    // Don't collapse an existing multi-selection just because
                    // you pressed on one of its members — that's what lets
                    // you drag the whole group. A plain click with no drag
                    // still collapses to just this one, via onAlbumClicked().
                    if (!(m_selectedAlbumIds.size() > 1 && m_selectedAlbumIds.contains(albumId)))
                        selectAlbumButton(albumId);
                }, Qt::QueuedConnection);
            }
            return false; // let Qt continue to handle press normally
        }

        if (event->type() == QEvent::MouseMove) {
            QMouseEvent *me = static_cast<QMouseEvent*>(event);
            if ((me->buttons() & Qt::LeftButton) && m_dragAlbumId == albumId) {
                if (!m_dragInProgress &&
                    (me->pos() - m_dragStartPos).manhattanLength()
                        >= QApplication::startDragDistance())
                {
                    m_dragInProgress = true;

                    bool multiDrag = m_selectedAlbumIds.size() > 1
                                     && m_selectedAlbumIds.contains(albumId);

                    auto *mime = new QMimeData;
                    if (multiDrag) {
                        // Drag the whole group, in on-screen (row-major) order.
                        QByteArray payload;
                        QDataStream stream(&payload, QIODevice::WriteOnly);
                        QList<int> orderedIds;
                        for (QPushButton *b : m_albumButtonOrder) {
                            int id = b->property("albumId").toInt();
                            if (m_selectedAlbumIds.contains(id))
                                orderedIds << id;
                        }
                        stream << orderedIds;
                        mime->setData("application/x-albumids", payload);
                    } else {
                        mime->setData("application/x-albumid",
                                      QByteArray::number(albumId));
                    }

                    // Drag pixmap: use the button's current icon or a plain square
                    QPixmap dragPm;
                    if (!btn->icon().isNull())
                        dragPm = btn->icon().pixmap(64, 64);
                    else {
                        dragPm = QPixmap(64, 64);
                        dragPm.fill(QColor(80, 80, 80));
                    }

                    auto *drag = new QDrag(btn);
                    drag->setMimeData(mime);
                    drag->setPixmap(dragPm);
                    drag->setHotSpot(QPoint(dragPm.width() / 2, dragPm.height() / 2));

                    drag->exec(Qt::CopyAction);
                    m_dragInProgress = false;
                    m_dragAlbumId    = -1;
                    return true; // swallow the move event
                }
            }
            return false;
        }

        if (event->type() == QEvent::MouseButtonDblClick) {
            QMouseEvent *me = static_cast<QMouseEvent*>(event);
            if (me->button() == Qt::LeftButton) {
                m_dragAlbumId    = -1;
                m_dragInProgress = false;
                onAlbumDoubleClicked(btn);
                return true;
            }
        }
        if (event->type() == QEvent::ContextMenu) {
            auto it = m_albumVariants.find(albumId);
            if (it == m_albumVariants.end() || it.value().size() <= 1)
                return false;  // no variants — let default context menu (none) through

            QMenu menu(btn);

            // ─── ADD THIS LINE TO FIX THE COLOR ───
            // This gives it a clean, dark aesthetic that matches your translucent panels
            menu.setStyleSheet(
                "QMenu { background-color: #222222; color: #cccccc; border: 1px solid #444444; padding: 4px; }"
                "QMenu::item { padding: 4px 20px 4px 20px; background: transparent; }"
                "QMenu::item:selected { background-color: rgba(255, 255, 255, 0.15); color: #ffffff; }"
                "QMenu::item:disabled { color: #555555; }"
                "QMenu::separator { height: 1px; background: #444444; margin: 4px 0px; }"
                );
            // ──────────────────────────────────────

            menu.addAction("Select Version:")->setEnabled(false);
            menu.addSeparator();

            int currentVariantId = m_selectedVariant.value(albumId, albumId);
            for (const Album &variant : it.value()) {
                QAction *act = menu.addAction(variant.title);
                act->setCheckable(true);
                act->setChecked(variant.id == currentVariantId);
                connect(act, &QAction::triggered, this, [this, albumId, variant]() {
                    m_selectedVariant[albumId] = variant.id;

                    // Swap button art
                    auto btnIt = m_albumButtons.find(albumId);
                    if (btnIt != m_albumButtons.end()) {
                        QPushButton *b = btnIt.value();
                        if (!variant.artPath.isEmpty()) {
                            QMetaObject::invokeMethod(m_coverLoader,
                                                      [this, albumId, artPath = variant.artPath]{
                                                          m_coverLoader->loadCovers({{albumId, artPath}});
                                                      });
                        } else {
                            b->setIcon(QIcon());
                            b->setText("♪");
                        }
                    }

                    // Update year label to match selected variant
                    auto ylIt = m_albumYearLabels.find(albumId);
                    if (ylIt != m_albumYearLabels.end())
                        ylIt.value()->setText(variant.year ? QString::number(variant.year) : "");
                    // Update title label to match selected variant
                    auto tlIt = m_albumTitleLabels.find(albumId);
                    if (tlIt != m_albumTitleLabels.end())
                        tlIt.value()->setText(variant.title);
                });
            }

            auto *me = static_cast<QContextMenuEvent*>(event);
            menu.exec(me->globalPos());
            return true;
        }
    }

    return QMainWindow::eventFilter(watched, event);
}

// ---------------------------------------------------------------------------
void MainWindow::playTrack(const QString &filePath)
{
    QStringList paths = m_playlistView->filePaths();
    int idx = paths.indexOf(filePath);
    if (idx < 0) return;
    m_gst->playIndex(idx);
    m_playPauseButton->setText("⏸");
}

void MainWindow::startTagLoading()
{
    QStringList paths = m_playlistView->filePaths();
    QMetaObject::invokeMethod(m_tagLoader, [this, paths]{
        m_tagLoader->load(paths);
    });
}

void MainWindow::onCoverReady(int albumId, const QImage &image)
{
    auto it = m_albumButtons.find(albumId);
    if (it == m_albumButtons.end()) return;
    QPushButton *btn = it.value();
    if (image.isNull()) return;
    btn->setText("");
    btn->setIcon(QIcon(QPixmap::fromImage(image)));
    // Smaller than the 120x120 button so the 2px selection border always
    // has visible room instead of being painted over by the art.
    btn->setIconSize(QSize(112, 112));
}

void MainWindow::onSettingsClicked()
{
    m_settingsWindow->openPage(SettingsWindow::PagePlaylist);
}
void MainWindow::onVolumeChanged(int value)
{
    if (m_settingVolumeProgrammatically) return;
    m_gst->setVolume(displayToRawVolume(sliderToDisplayPercent(value)));
}

// ---------------------------------------------------------------------------
// Status bar
// ---------------------------------------------------------------------------
void MainWindow::setupStatusBar()
{
    auto *bar = statusBar();
    bar->setSizeGripEnabled(false);
    bar->setStyleSheet(
        "QStatusBar { background-color: #262626; color: #ffffff; border-top: 1px solid #3a3a3a; }"
        "QStatusBar::item { border: none; }"
        );

    auto *container = new QWidget(bar);
    auto *hbox = new QHBoxLayout(container);
    hbox->setContentsMargins(8, 2, 8, 2);
    hbox->setSpacing(8);

    QString labelStyle = "QLabel { color: #ffffff; background: transparent; }";

    auto addSep = [&]{
        auto *sep = new QFrame(container);
        sep->setFrameShape(QFrame::VLine);
        sep->setFrameShadow(QFrame::Sunken);
        sep->setStyleSheet("color: #555;");
        hbox->addWidget(sep);
    };

    m_statusStateLabel = new QLabel("Stopped", container);
    m_statusStateLabel->setStyleSheet(labelStyle);
    hbox->addWidget(m_statusStateLabel);
    addSep();

    m_statusSelectionLabel = new QLabel("0 tracks | 0:00", container);
    m_statusSelectionLabel->setStyleSheet(labelStyle);
    hbox->addWidget(m_statusSelectionLabel);
    addSep();

    m_statusTimeLabel = new QLabel("0:00 / 0:00", container);
    m_statusTimeLabel->setStyleSheet(labelStyle);
    hbox->addWidget(m_statusTimeLabel);
    addSep();

    m_statusFormatLabel = new QLabel("", container);
    m_statusFormatLabel->setStyleSheet(labelStyle);
    hbox->addWidget(m_statusFormatLabel);
    addSep();

    m_statusReplayGainLabel = new QLabel("RG  Album: —   Track: —", container);
    m_statusReplayGainLabel->setStyleSheet(labelStyle);
    hbox->addWidget(m_statusReplayGainLabel);

    bar->addWidget(container);

    QSettings s("MusicPlayer", "musicplayer");
    bar->setVisible(s.value("statusbar/visible", true).toBool());
}

void MainWindow::updatePlaybackStateLabel(bool playing)
{
    if (!m_statusStateLabel) return;
    if (m_gst->currentIndex() < 0) {
        m_statusStateLabel->setText("Stopped");
        return;
    }
    m_statusStateLabel->setText(playing ? "Playing" : "Paused");
}

void MainWindow::updateNowPlayingFormatLabel(const QString &filePath)
{
    if (!m_statusFormatLabel) return;

    QString ext = QFileInfo(filePath).suffix().toUpper();
    QString text = ext;

    const std::string path = filePath.toUtf8().constData();
    QString lowerExt = ext.toLower();

    int sampleRate    = 0;
    int bitsPerSample = 0;

    if (lowerExt == "flac") {
        TagLib::FLAC::File f(path.c_str());
        if (f.audioProperties()) {
            sampleRate    = f.audioProperties()->sampleRate();
            bitsPerSample = f.audioProperties()->sampleWidth();
        }
    } else if (lowerExt == "m4a" || lowerExt == "aac") {
        TagLib::MP4::File f(path.c_str());
        if (f.audioProperties()) {
            sampleRate    = f.audioProperties()->sampleRate();
            bitsPerSample = f.audioProperties()->bitsPerSample();
        }
    } else {
        // Lossy / other formats: generic interface is fine, no meaningful
        // bit depth to report for these anyway.
        TagLib::FileRef ref(filePath.toUtf8().constData());
        if (!ref.isNull() && ref.audioProperties())
            sampleRate = ref.audioProperties()->sampleRate();
    }

    if (bitsPerSample > 0)
        text += QString(" · %1-bit").arg(bitsPerSample);
    if (sampleRate > 0)
        text += QString(" · %1 kHz").arg(sampleRate / 1000.0, 0, 'f', 1);

    m_statusFormatLabel->setText(text);
}

void MainWindow::updateSelectionPlaytimeLabel()
{
    if (!m_statusSelectionLabel) return;
    auto stats = m_playlistView->selectionStats();
    int count = stats.first;
    qint64 ms = stats.second;
    m_statusSelectionLabel->setText(
        QString("%1 %2 | %3").arg(count).arg(count == 1 ? "track" : "tracks").arg(formatMs(ms)));
}

void MainWindow::updatePlaylistTotalDuration()
{
    qint64 total = 0;
    for (const PlaylistEntry &e : m_playlistView->entries())
        total += e.durationMs;
    m_playlistTotalDurationMs = total;
}

void MainWindow::pollExternalVolume()
{
    if (m_volumeSliderBeingDragged) return;

    double raw = m_gst->volume();
    int sliderVal = displayPercentToSlider(rawToDisplayVolume(raw));
    bool changed = qAbs(sliderVal - m_volumeSlider->value()) >= 2;  // ignore float jitter

    if (changed) {
        m_settingVolumeProgrammatically = true;
        m_volumeSlider->setValue(sliderVal);
        m_settingVolumeProgrammatically = false;

        m_lastExternalVolumeActivity.restart();
        if (!m_volumeSyncBursting) {
            m_volumeSyncBursting = true;
            m_volumeSyncTimer->setInterval(kVolumeSyncBurstMs);
        }
    } else if (m_volumeSyncBursting &&
               m_lastExternalVolumeActivity.elapsed() > kVolumeSyncBurstWindowMs) {
        m_volumeSyncBursting = false;
        m_volumeSyncTimer->setInterval(kVolumeSyncIdleMs);
    }
}
// ---------------------------------------------------------------------------
// ReplayGain
// ---------------------------------------------------------------------------
bool MainWindow::playlistIsSingleAlbum() const
{
    QList<PlaylistEntry> entries = m_playlistView->entries();
    if (entries.isEmpty()) return false;
    const QString album  = entries.first().album;
    const QString artist = entries.first().artist;
    for (const PlaylistEntry &e : entries)
        if (e.album != album || e.artist != artist)
            return false;
    return true;
}

void MainWindow::updateReplayGain()
{
    QSettings s("MusicPlayer", "musicplayer");
    QString mode = s.value("replaygain/mode", "none").toString();

    const PlaylistEntry *e = m_playlistView->entryForItem(m_playlistView->currentItem());

    // Always display the raw tags, independent of whether RG processing is on.
    if (m_statusReplayGainLabel) {
        if (e) {
            QString albumStr = e->hasRgAlbumGain
                                   ? QString("%1 dB").arg(e->rgAlbumGain, 0, 'f', 1)
                                   : "n/a";
            QString trackStr = e->hasRgTrackGain
                                   ? QString("%1 dB").arg(e->rgTrackGain, 0, 'f', 1)
                                   : "n/a";
            m_statusReplayGainLabel->setText(
                QString("RG  Album: %1   Track: %2").arg(albumStr, trackStr));
        } else {
            m_statusReplayGainLabel->setText("RG  Album: —   Track: —");
        }
    }

    if (mode == "none" || !e) {
        m_gst->setReplayGainFactor(1.0);
        return;
    }

    if (mode == "playlist")
        mode = playlistIsSingleAlbum() ? "album" : "track";

    bool   hasGain = (mode == "album") ? e->hasRgAlbumGain : e->hasRgTrackGain;
    double gainDb  = (mode == "album") ? e->rgAlbumGain    : e->rgTrackGain;

    double preampDb = hasGain
                          ? s.value("replaygain/preampWithRG", 0.0).toDouble()
                          : s.value("replaygain/preampWithoutRG", 0.0).toDouble();

    double totalDb = (hasGain ? gainDb : 0.0) + preampDb;
    double factor  = qPow(10.0, totalDb / 20.0);

    qDebug().nospace() << "ReplayGain: track=\"" << e->title << "\""
                       << " mode=" << mode
                       << " hasGain=" << hasGain
                       << " gainDb=" << gainDb
                       << " preampDb=" << preampDb
                       << " totalDb=" << totalDb
                       << " factor=" << factor;

    m_gst->setReplayGainFactor(factor);
}
