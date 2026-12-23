#include "mainwindow.h"
//#include "colorthief.h"
#include "palettegenerator.h"
//#include "doubleClick.h"
#include "tagLoader.h"
#include "tagEditorDialog.h"
#include "lyricsloader.h"
#include "lyricswidget.h"
#include "browserwidget.h"

#include <taglib/fileref.h>
#include <taglib/tag.h>
#include <taglib/audioproperties.h>
#include <taglib/flacfile.h>
#include <taglib/mp4file.h>
#include <taglib/tpropertymap.h>
#include <taglib/tstring.h>


#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QSplitter>
#include <QFileDialog>
#include <QStandardPaths>
#include <QMessageBox>
#include <QItemSelectionModel>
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
#include <QMenuBar>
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

    m_lastfm = new LastfmScrobbler(m_db, this);   // parented — Qt cleans it up, no manual thread/delete needed
    m_lastfm->loadSettings();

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
                if (m_lastfm) playing ? m_lastfm->playbackResumed() : m_lastfm->playbackPaused();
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
    connect(m_lyricsLoader, &LyricsLoader::instrumentalFound,
            m_lyricsWidget, &LyricsWidget::showInstrumental, Qt::QueuedConnection);

    connect(m_settingsWindow, &SettingsWindow::hardScanRequested,
            this, [this](const QString &folder){
                m_statusScanLabel->setText("Scanning library…");
                m_statusScanLabel->setVisible(true);
                m_db->clearAll();   // safe on main thread before scan starts
                QMetaObject::invokeMethod(m_scanner, [this, folder]{
                    m_scanner->scan({folder}, Scanner::HardScan);
                });
            });

    connect(m_settingsWindow, &SettingsWindow::softScanRequested,
            this, [this](const QString &folder){
                m_statusScanLabel->setText("Scanning library…");
                m_statusScanLabel->setVisible(true);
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

    // Must run after tagLoader/lyricsLoader/etc. all exist above, since
    // restoring a track fires the normal trackChanged path (art, lyrics,
    // tag refresh) exactly as if the user had clicked it.
    restorePlaylistState();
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

// Returns the user's ranked "default variant" priority list (see
// SettingsWindow's Album Browser page). Falls back to [Original] if never
// saved, so an upgrade from the old first/last combo — or a fresh
// install — just shows each album's un-suffixed release, same as before.
static QStringList loadDefaultPriority()
{
    QSettings s("MusicPlayer", "musicplayer");
    QStringList saved = s.value("library/variantDefaultPriority").toStringList();
    if (saved.isEmpty())
        saved << Database::kOriginalToken;
    return saved;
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
    setWindowTitle("foobor");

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
    m_browserContainer = makePanel("Browser", m_browserWidget, this);
    m_artistAlbumSplit->addWidget(m_browserContainer);

    connect(m_browserWidget, &BrowserWidget::fieldsChanged,
            this, &MainWindow::onBrowserFieldsChanged);
    connect(m_browserWidget, &BrowserWidget::selectionChanged,
            this, &MainWindow::onBrowserSelectionChanged);

    m_albumModel    = new AlbumListModel(this);
    m_albumGridView = new AlbumGridView(this);
    m_albumGridView->setModel(m_albumModel);
    m_albumPanel = makePanel("Albums", m_albumGridView, this);

    connect(m_albumModel, &AlbumListModel::coverNeeded, this, [this](int albumId, QString artPath){
        QMetaObject::invokeMethod(m_coverLoader, [this, albumId, artPath]{
            m_coverLoader->loadCovers({{albumId, artPath}});
        });
    });
    connect(m_albumGridView, &QAbstractItemView::clicked,
            this, &MainWindow::onAlbumClicked);
    connect(m_albumGridView, &QAbstractItemView::doubleClicked,
            this, &MainWindow::onAlbumDoubleClicked);
    connect(m_albumGridView->selectionModel(), &QItemSelectionModel::currentChanged,
            this, [this](const QModelIndex &current, const QModelIndex &) {
                if (!current.isValid() || !m_artistInfoWidget->isVisible()) return;
                Album active = m_albumModel->activeAlbumAt(current);
                m_artistInfoWidget->filterToYear(active.year, active.title);
            });
    connect(m_albumGridView, &AlbumGridView::albumEnterActivated,
            this, &MainWindow::performAlbumEnterAction);

    m_artistInfoWidget = new ArtistInfoWidget(this);
    m_artistInfoWidget->setVisible(false);

    // Connected here — not at the removed duplicate creation above — so it
    // binds to the widget that actually ends up in the splitter below.
    // Connecting at the earlier duplicate silently wired this signal to an
    // orphaned, never-shown widget, which is why clicking a band member's
    // name has done nothing until now.
    connect(m_artistInfoWidget, &ArtistInfoWidget::personLinkClicked,
            this, &MainWindow::navigateToArtist);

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
                int activeId = m_albumModel->activeVariantIdForAlbumId(albumId);
                QList<PlaylistEntry> entries = albumEntries(activeId);
                m_playlistView->insertEntries(entries, atTrackIndex);
                m_gst->setPlaylist(m_playlistView->filePaths());
                startTagLoading();
            });

    connect(m_playlistView, &PlaylistWidget::albumsDroppedAt,
            this, [this](QList<int> albumIds, int atTrackIndex) {
                QList<PlaylistEntry> entries;
            for (int albumId : albumIds) {
                int activeId = m_albumModel->activeVariantIdForAlbumId(albumId);
                entries << albumEntries(activeId);
            }
                m_playlistView->insertEntries(entries, atTrackIndex);
                m_gst->setPlaylist(m_playlistView->filePaths());
                startTagLoading();
            });

    connect(m_playlistView, &PlaylistWidget::settingsRequested, this, [this]{
        m_settingsWindow->openPage(SettingsWindow::PagePlaylist);
    });

connect(m_playlistView, &PlaylistWidget::settingsRequested, this, [this]{
        m_settingsWindow->openPage(SettingsWindow::PagePlaylist);
    });

    connect(m_playlistView, &PlaylistWidget::filesDroppedAt,
            this, [this](QStringList filePaths, int atTrackIndex) {
                QList<PlaylistEntry> entries;
                for (const QString &p : filePaths)
                    entries << entryFromFile(p);
                m_playlistView->insertEntries(entries, atTrackIndex);
                m_gst->setPlaylist(m_playlistView->filePaths());
                startTagLoading();
            });

    connect(m_playlistView, &PlaylistWidget::editTagsRequested, this, [this](const QStringList &filePaths){
        auto *dlg = new TagEditorDialog(filePaths, this);
        if (!dlg->isValid()) { dlg->deleteLater(); return; }


        connect(dlg, &TagEditorDialog::tagsSaved, this,
                [this](const QString &path, const QHash<QString,QString> &tags){
                    QString rawTitle = tags.value("title");
                    QString title = rawTitle.trimmed().isEmpty() ? QFileInfo(path).baseName() : rawTitle;
                    int trackNum = tags.value("tracknumber").section('/', 0, 0).toInt();
                    int discNum  = tags.contains("discnumber")
                                       ? tags.value("discnumber").section('/', 0, 0).toInt()
                                       : 1;
                    m_db->updateTrackTagFields(path, title, trackNum, discNum);
                    m_playlistView->applyTagEdit(path, tags);
                });

        dlg->exec();
        dlg->deleteLater();
    });

    connect(m_playlistView, &PlaylistWidget::entriesChanged, this, [this]{
        m_gst->setPlaylist(m_playlistView->filePaths());
        updatePlaylistTiming();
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
    m_settingsWindow->setLastfmScrobbler(m_lastfm);
    m_settingsWindow->setAttribute(Qt::WA_DeleteOnClose, false);

    applyPerformanceSettings();
    connect(m_settingsWindow, &SettingsWindow::performanceSettingsChanged,
            this, &MainWindow::applyPerformanceSettings);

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

    connect(m_settingsWindow, &SettingsWindow::lyricSettingsChanged,
            m_lyricsWidget, &LyricsWidget::reloadSettings);

    connect(m_settingsWindow, &SettingsWindow::artistListSettingsChanged,
            this, &MainWindow::refreshBrowserData);

    connect(m_settingsWindow, &SettingsWindow::colourSettingsChanged,
            this, [this]{
                if (!m_currentArtPixmap.isNull())
                    extractColorPalette(m_currentArtPixmap);
            });

    connect(m_gst, &GstPlayer::positionChanged,
            m_lyricsWidget, &LyricsWidget::setPosition);

    connect(m_gst, &GstPlayer::pcmAvailable,
            m_spectrumAnalyzer, &SpectrumAnalyzer::onPcmAvailable,
            Qt::QueuedConnection);

    // Tab-zone handling: Browser → Albums → Playlist, and Backtab in
    // reverse. One widget per zone now instead of N buttons, so the normal
    // Qt focus chain does this for free — no eventFilter code needed.
    setTabOrder(m_browserWidget, m_albumGridView);
    setTabOrder(m_albumGridView, m_playlistView);

    setupMenuBar();

    setupStatusBar();
    restoreLayout();
}

// ---------------------------------------------------------------------------
void MainWindow::applyPerformanceSettings()
{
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

    // Keep the View menu's checkable actions in sync regardless of which
    // surface changed the setting — Settings dialog Apply/OK, or the menu
    // itself. Guarded: this also runs once during setupUi(), right after
    // m_settingsWindow exists but before setupMenuBar() has created these.
    if (m_viewBgAnimAction)   m_viewBgAnimAction->setChecked(bgEnabled);
    if (m_viewSpecAnimAction) m_viewSpecAnimAction->setChecked(specEnabled);
}

// ---------------------------------------------------------------------------
// Standard File/Edit/View menu bar. Library actions delegate to
// SettingsWindow — same folder-selection/rescan logic the Settings →
// Library buttons already use, extracted there into named methods so both
// callers share one implementation instead of two copies drifting apart.
void MainWindow::setupMenuBar()
{
#ifndef Q_OS_MACOS
    // macOS uses the system menu bar, which ignores stylesheets — leave it native.
    menuBar()->setStyleSheet(
        "QMenuBar {"
        "  background-color: #262626;"
        "  color: #ffffff;"
        "}"
        "QMenuBar::item {"
        "  background: transparent;"
        "  padding: 4px 10px;"
        "}"
        "QMenuBar::item:selected {"
        "  background-color: #3a3a3a;"
        "}"
        "QMenu {"
        "  background-color: #262626;"
        "  color: #ffffff;"
        "  border: 1px solid #3a3a3a;"
        "}"
        "QMenu::item {"
        "  padding: 4px 24px 4px 20px;"
        "}"
        "QMenu::item:selected {"
        "  background-color: #3a3a3a;"
        "}"
        "QMenu::separator {"
        "  height: 1px;"
        "  background: #3a3a3a;"
        "  margin: 4px 6px;"
        "}"
        );
#endif

    // ── File ────────────────────────────────────────────────────────────────
    QMenu *fileMenu = menuBar()->addMenu("&File");
    QMenu *libraryMenu = fileMenu->addMenu("Library");

    QAction *chooseFolderAct = libraryMenu->addAction("Choose library folder…");
    connect(chooseFolderAct, &QAction::triggered,
            m_settingsWindow, &SettingsWindow::chooseLibraryFolderAndFullRescan);

    QAction *fullRescanAct = libraryMenu->addAction("Full rescan");
    connect(fullRescanAct, &QAction::triggered,
            m_settingsWindow, &SettingsWindow::fullRescanSavedFolder);

    QAction *softRefreshAct = libraryMenu->addAction("Soft refresh");
    connect(softRefreshAct, &QAction::triggered,
            m_settingsWindow, &SettingsWindow::softRefreshSavedFolder);

    fileMenu->addSeparator();

    QAction *quitAct = fileMenu->addAction("&Quit");
    quitAct->setShortcut(QKeySequence::Quit);
    quitAct->setMenuRole(QAction::QuitRole);          // macOS: moves to the app menu (Cmd+Q)
    connect(quitAct, &QAction::triggered, qApp, &QApplication::quit);

    // ── Edit ────────────────────────────────────────────────────────────────
    QMenu *editMenu = menuBar()->addMenu("&Edit");
    QAction *settingsAct = editMenu->addAction("Settings…");
    settingsAct->setMenuRole(QAction::PreferencesRole); // macOS: app menu, Cmd+,
    connect(settingsAct, &QAction::triggered, this, [this]{
        m_settingsWindow->openLastPage();
    });

    // ── View ────────────────────────────────────────────────────────────────
    QMenu *viewMenu = menuBar()->addMenu("&View");
    QSettings s("MusicPlayer", "musicplayer");

    m_viewBgAnimAction = viewMenu->addAction("Animated Background");
    m_viewBgAnimAction->setCheckable(true);
    m_viewBgAnimAction->setChecked(s.value("background/animationsEnabled", true).toBool());
    connect(m_viewBgAnimAction, &QAction::toggled, this, [this](bool on){
        QSettings s("MusicPlayer", "musicplayer");
        s.setValue("background/animationsEnabled", on);
        applyPerformanceSettings();
    });

    m_viewSpecAnimAction = viewMenu->addAction("Spectrum Animation");
    m_viewSpecAnimAction->setCheckable(true);
    m_viewSpecAnimAction->setChecked(s.value("spectrum/animationsEnabled", true).toBool());
    connect(m_viewSpecAnimAction, &QAction::toggled, this, [this](bool on){
        QSettings s("MusicPlayer", "musicplayer");
        s.setValue("spectrum/animationsEnabled", on);
        applyPerformanceSettings();
    });

    // ── Help / updates ──────────────────────────────────────────────────────
    m_updater = new Updater(this);
    QMenu *helpMenu = menuBar()->addMenu("&Help");
    QAction *updateAct = helpMenu->addAction("Check for Updates…");
    updateAct->setMenuRole(QAction::ApplicationSpecificRole);   // macOS: app menu
    connect(updateAct, &QAction::triggered, this, [this]{ m_updater->checkForUpdates(true); });
    // Quiet background check shortly after startup (at most every 12h; only speaks up if there is an update).
    QTimer::singleShot(5000, this, [this]{ m_updater->checkForUpdates(false); });
}

// ---------------------------------------------------------------------------
void MainWindow::loadArtists()
{
    refreshBrowserData();
}


// ---------------------------------------------------------------------------
void MainWindow::loadAlbumCovers(const QList<Database::AlbumGroup> &groups)
{
    m_albumModel->setGroups(groups);

    QList<QPair<int, QString>> toLoad;
    for (const Database::AlbumGroup &group : groups) {
        const Album &display = group.defaultVariant;
        if (!display.artPath.isEmpty())
            toLoad.append({display.id, display.artPath});
    }

    if (!toLoad.isEmpty()) {
        QMetaObject::invokeMethod(m_coverLoader, [this, toLoad]{
            m_coverLoader->loadCovers(toLoad);
        });
    }
}


// ---------------------------------------------------------------------------
// Enter-key dispatch for the current album. Mirrors click/double-click
// behaviour but configurable via Settings → Library → Keyboard navigation.
// Not called yet this pass — AlbumGridView doesn't intercept Enter until
// its keyPressEvent override exists.
void MainWindow::performAlbumEnterAction(const QModelIndex &index)
{
    if (!index.isValid()) return;

    QSettings s("MusicPlayer", "musicplayer");
    QString action = s.value("browser/enterAction", "playAndLoad").toString();

    if (action == "playAndLoad") {
        onAlbumDoubleClicked(index);
        return;
    }

    int activeId = m_albumModel->activeVariantIdAt(index);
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
}

// ---------------------------------------------------------------------------
// Helper: build PlaylistEntry list for an album without touching the widget.
QList<PlaylistEntry> MainWindow::albumEntries(int albumId)
{
    Album album = m_db->albumById(albumId);
    QString artistName = m_db->artistById(album.artistId).name;

    // Browsing by the per-track Artist field restricts a clicked album to
    // just that artist's tracks (e.g. one featured song), rather than every
    // track on the album — see m_currentArtistFilter.
    QList<Track> tracks = m_currentArtistFilter.isEmpty()
                              ? m_db->tracksByAlbum(albumId)
                              : m_db->tracksByAlbumForArtist(albumId, m_currentArtistFilter);

    QList<PlaylistEntry> entries;
    for (const Track &t : tracks) {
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
PlaylistEntry MainWindow::entryFromFile(const QString &filePath)
{
    PlaylistEntry e;
    e.filePath = filePath;

    const QString baseName = QFileInfo(filePath).baseName();

    TagLib::FileRef ref(filePath.toUtf8().constData());
    if (ref.isNull() || !ref.tag() || !ref.file()) {
        // Unreadable tags: still queue it (GStreamer may play it fine).
        e.title  = baseName;
        e.artist = "Unknown Artist";
        e.album  = "Unknown Album";
        return e;
    }

    auto toQ = [](const TagLib::String &s) {
        return QString::fromStdString(s.to8Bit(true));
    };

    TagLib::PropertyMap props = ref.file()->properties();
    auto getProp = [&](const char *key) -> QString {
        auto it = props.find(key);
        if (it != props.end() && !it->second.isEmpty())
            return toQ(it->second.front());
        return {};
    };

    // Same as Scanner: "-6.50 dB" -> -6.5
    auto parseRg = [](const QString &raw, double &out) {
        QString s = raw.trimmed();
        s.remove("dB", Qt::CaseInsensitive);
        bool ok = false;
        double v = s.trimmed().toDouble(&ok);
        if (ok) out = v;
        return ok;
    };

    QString albumArtist = getProp("ALBUMARTIST");
    if (albumArtist.isEmpty()) albumArtist = getProp("ALBUM ARTIST");
    if (albumArtist.isEmpty()) albumArtist = toQ(ref.tag()->artist());
    if (albumArtist.isEmpty()) albumArtist = "Unknown Artist";

    QString album = toQ(ref.tag()->album());
    if (album.isEmpty()) album = "Unknown Album";

    QString title = toQ(ref.tag()->title());
    if (title.isEmpty()) title = baseName;

    e.title       = title;
    e.artist      = albumArtist;   // same as albumEntries(): the album artist
    e.album       = album;
    e.genre       = toQ(ref.tag()->genre());
    e.year        = static_cast<int>(ref.tag()->year());
    e.trackNumber = static_cast<int>(ref.tag()->track());

    const QString discStr = getProp("DISCNUMBER");
    e.discNumber = discStr.isEmpty() ? 1 : discStr.split('/').first().toInt();

    if (ref.audioProperties())
        e.durationMs = ref.audioProperties()->lengthInMilliseconds();

    e.hasRgTrackGain = parseRg(getProp("REPLAYGAIN_TRACK_GAIN"), e.rgTrackGain);
    parseRg(getProp("REPLAYGAIN_TRACK_PEAK"), e.rgTrackPeak);
    e.hasRgAlbumGain = parseRg(getProp("REPLAYGAIN_ALBUM_GAIN"), e.rgAlbumGain);
    parseRg(getProp("REPLAYGAIN_ALBUM_PEAK"), e.rgAlbumPeak);

    // Cached cover if the library already has this album, otherwise pull
    // the embedded art into the same cache. Empty if the file has none.
    e.artPath = Scanner::ensureArtCached(filePath, albumArtist, album);

    return e;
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
    // Empty for every branch except a genuine Artist-field selection below —
    // covers summary rows and Album Artist browsing too, so a stale filter
    // never survives switching away from Artist.
    m_currentArtistFilter = fieldValues.value(BrowserWidget::Field::Artist);

    QStringList suffixes           = loadVariantSuffixes();
    bool        preferFirstRelease = loadPreferFirstRelease();
    QStringList defaultPriority    = loadDefaultPriority();

    if (summaryId == 0 || (summaryId < 0 && fieldValues.isEmpty())) {
        loadAlbumCovers(m_db->albumGroupsByArtist(-1, suffixes, preferFirstRelease, defaultPriority));
        m_artistInfoWidget->setVisible(false);
        return;
    }
    if (summaryId == 1) {
        loadAlbumCovers(m_db->albumGroupsRecentlyAdded(suffixes, preferFirstRelease, defaultPriority));
        m_artistInfoWidget->setVisible(false);
        return;
    }
    if (summaryId == 2) {
        loadAlbumCovers(m_db->albumGroupsRecentlyReleased(suffixes, preferFirstRelease, defaultPriority));
        m_artistInfoWidget->setVisible(false);
        return;
    }

    QMap<QString, QString> dbMap;
    for (auto it = fieldValues.constBegin(); it != fieldValues.constEnd(); ++it)
        dbMap[BrowserWidget::fieldName(it.key())] = it.value();

    loadAlbumCovers(m_db->albumGroupsByFieldSelection(dbMap, suffixes, preferFirstRelease, defaultPriority));

    // Show band info panel when browsing by either Album Artist or the
    // per-track Artist field (e.g. after navigateToArtist() jumps here via
    // a band-member link) — whichever name comes through, if it turns out
    // to have its own recorded band_members it gets the same page.
    QString artistName = fieldValues.value(BrowserWidget::Field::AlbumArtist);
    if (artistName.isEmpty())
        artistName = fieldValues.value(BrowserWidget::Field::Artist);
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
// Jumps the Browser + Album grid to a specific artist's own page — used by
// ArtistInfoWidget::personLinkClicked (clicking a band member's name).
// Switches the browser to the per-track Artist field and selects the
// matching row, firing the same selectionChanged path a real click would,
// so the album grid and info-panel visibility follow normally. Falls back
// to the old read-only bio/credits view if this person has no
// track_artists links yet — better than a dead click.
void MainWindow::navigateToArtist(const QString &name)
{
    m_browserWidget->setActiveField(BrowserWidget::Field::Artist);
    if (!m_browserWidget->selectRowByValue(name)) {
        m_artistInfoWidget->showPersonPage(name, m_db);
        m_artistInfoWidget->setVisible(true);
    }
}

// ---------------------------------------------------------------------------
// Single click: load the album into the playlist. Does NOT start playback.
// Selection (the highlighted border) is handled natively by AlbumGridView's
// selection model now — this only handles the playlist side effect. No
// m_dragInProgress guard needed either: Qt's clicked() doesn't fire after a
// drag the way QPushButton::clicked() used to.
void MainWindow::onAlbumClicked(const QModelIndex &index)
{
    if (!index.isValid()) return;

    QSettings s("MusicPlayer", "musicplayer");
    if (!s.value("browser/singleClickLoadsPlaylist", true).toBool())
        return;   // selection itself is handled natively by the selection model

    int activeId = m_albumModel->activeVariantIdAt(index);
    QList<PlaylistEntry> entries = albumEntries(activeId);
    m_playlistView->setEntries(entries);
    m_gst->setPlaylist(m_playlistView->filePaths());
    startTagLoading();
}

// Double click: load selected album variant and start playing.
void MainWindow::onAlbumDoubleClicked(const QModelIndex &index)
{
    if (!index.isValid()) return;

    int activeId = m_albumModel->activeVariantIdAt(index);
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
    updatePlaylistTiming();   // recompute elapsed-before-current now that the row has moved
    m_playlistView->setCurrentRow(index);
    m_seekBar->setRange(0, 0);
    m_seekBar->setValue(0);
    m_timeLabel->setText("0:00 / 0:00");
    updateReplayGain();

    const PlaylistEntry *e = m_playlistView->entryForItem(m_playlistView->currentItem());
    if (e) {
        if (m_lastfm) m_lastfm->trackStarted(*e);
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
            qint64 elapsedInPlaylist = m_playlistElapsedBeforeCurrentMs + position;
            m_statusTimeLabel->setText(formatMs(position) + " / " + formatMs(dur) +
                                       " (" + formatMs(elapsedInPlaylist) + " / " +
                                       formatMs(m_playlistTotalDurationMs) + ")");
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
    statusBar()->showMessage("Scanning…");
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
    m_statusScanLabel->setText(
        QString("Scan complete — %1 added, %2 updated").arg(added).arg(updated));
    m_statusScanLabel->setVisible(true);
    QTimer::singleShot(5000, this, [this]{ m_statusScanLabel->setVisible(false); });
}

void MainWindow::onRefreshClicked()
{
    loadArtists();
    statusBar()->showMessage("Library refreshed.", 4000);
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

    QByteArray playlistData;
    QDataStream playlistStream(&playlistData, QIODevice::WriteOnly);
    playlistStream << m_playlistView->entries();
    s.setValue("playlist/savedEntries", playlistData);
    s.setValue("playlist/savedCurrentRow", m_currentPlaylistRow);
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

// ---------------------------------------------------------------------------
// Restores the playlist and current track from the last session, loaded
// paused (not playing) at the top of the track — hitting play resumes from
// there. Reuses the exact same trackChanged path a live click on a track
// would take, so art/lyrics/ReplayGain/tag-refresh all happen identically.
void MainWindow::restorePlaylistState()
{
    QSettings s("MusicPlayer", "musicplayer");
    QByteArray data = s.value("playlist/savedEntries").toByteArray();
    if (data.isEmpty()) return;

    QDataStream stream(data);
    QList<PlaylistEntry> entries;
    stream >> entries;
    if (entries.isEmpty()) return;

    m_playlistView->setEntries(entries);   // also fires entriesChanged -> m_gst->setPlaylist(...)
    startTagLoading();

    int savedRow = s.value("playlist/savedCurrentRow", -1).toInt();
    if (savedRow >= 0 && savedRow < entries.size())
        m_gst->loadIndex(savedRow);   // paused load; trackChanged -> onTrackChanged does the rest
}

void MainWindow::closeEvent(QCloseEvent *event)
{
    saveLayout();
    QMainWindow::closeEvent(event);
}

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
    m_albumModel->updateCoverImage(albumId, image);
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
    addSep();

    m_statusScanLabel = new QLabel("", container);
    m_statusScanLabel->setStyleSheet(labelStyle);
    m_statusScanLabel->setVisible(false);
    hbox->addWidget(m_statusScanLabel);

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
            bitsPerSample = f.audioProperties()->bitsPerSample();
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

void MainWindow::updatePlaylistTiming()
{
    QList<PlaylistEntry> entries = m_playlistView->entries();

    qint64 total = 0;
    for (const PlaylistEntry &e : entries)
        total += e.durationMs;
    m_playlistTotalDurationMs = total;

    qint64 elapsedBeforeCurrent = 0;
    for (int i = 0; i < entries.size() && i < m_currentPlaylistRow; ++i)
        elapsedBeforeCurrent += entries[i].durationMs;
    m_playlistElapsedBeforeCurrentMs = elapsedBeforeCurrent;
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
