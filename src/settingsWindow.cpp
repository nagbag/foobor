#include "settingsWindow.h"
#include "database.h"
#include "spectrumwidget.h"
#include <QHBoxLayout>
#include <QVBoxLayout>
#include <QFormLayout>
#include <QDialogButtonBox>
#include <QGroupBox>
#include <QHeaderView>
#include <QScrollArea>
#include <QFileDialog>
#include <QStandardPaths>
#include <QMessageBox>
#include <QKeySequenceEdit>
#include "lastfmscrobbler.h"

// ---------------------------------------------------------------------------
// Static data
// ---------------------------------------------------------------------------

const QStringList SettingsWindow::k_swatchNames = {
    "Vibrant", "LightVibrant", "DarkVibrant",
    "Muted",   "LightMuted",   "DarkMuted"
};

static const QList<QPair<QString,QString>> k_defaultMappings = {
    { "elements",  "LightMuted"  },
    { "transport", "DarkMuted"   },
    { "seekbar",   "DarkVibrant" },
    { "buttons",   "Vibrant"     },
    { "spectrum",  "Vibrant"     },
    };

static const QList<QPair<QString,QString>> k_elementLabels = {
    { "elements",  "Text / labels"     },
    { "transport", "Transport bar"     },
    { "seekbar",   "Seek / volume bar" },
    { "buttons",   "Play button"       },
    { "spectrum",  "Spectrum bars"     },
    };

// Centered checkbox for the playlist column table's "Show" cell — same
// wrapping pattern as the Shortcuts page's "Global" checkbox cell.
QWidget *SettingsWindow::makeColumnShowCheckbox(bool checked)
{
    auto *cell = new QWidget;
    auto *hbox = new QHBoxLayout(cell);
    hbox->setContentsMargins(0, 0, 0, 0);
    hbox->setAlignment(Qt::AlignCenter);
    auto *chk = new QCheckBox;
    chk->setChecked(checked);
    hbox->addWidget(chk);
    return cell;
}

// ---------------------------------------------------------------------------
// Constructor
// ---------------------------------------------------------------------------

SettingsWindow::SettingsWindow(QWidget *parent)
    : QDialog(parent)
{
    setWindowTitle("Settings");
    setMinimumSize(680, 520);
    resize(760, 720);   // Library/Spectrum pages are dense — open big enough to avoid squishing

    auto *outer = new QVBoxLayout(this);
    outer->setContentsMargins(0, 0, 0, 0);
    outer->setSpacing(0);

    auto *root = new QHBoxLayout;
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(0);

    m_categoryList = new QTreeWidget(this);
    m_categoryList->setFixedWidth(150);
    m_categoryList->setFrameShape(QFrame::NoFrame);
    m_categoryList->setHeaderHidden(true);

    auto addTopLevelPage = [this](const QString &label, Page page) {
        auto *item = new QTreeWidgetItem(m_categoryList, {label});
        item->setData(0, Qt::UserRole, static_cast<int>(page));
        return item;
    };
    auto addHeader = [this](QTreeWidgetItem *parent, const QString &label) {
        auto *item = parent ? new QTreeWidgetItem(parent, {label})
                            : new QTreeWidgetItem(m_categoryList, {label});
        item->setData(0, Qt::UserRole, -1);   // header only, not a page
        return item;
    };
    auto addChildPage = [](QTreeWidgetItem *parent, const QString &label, Page page) {
        auto *item = new QTreeWidgetItem(parent, {label});
        item->setData(0, Qt::UserRole, static_cast<int>(page));
        return item;
    };

    addTopLevelPage("General",  PageGeneral);
    addTopLevelPage("Playback", PagePlayback);

    auto *uiItem = addHeader(nullptr, "User Interface");
    addChildPage(uiItem, "Album browser", PageAlbumBrowser);
    addChildPage(uiItem, "Artist list",   PageArtistList);
    addChildPage(uiItem, "Playlist",      PagePlaylist);
    addChildPage(uiItem, "Lyric Display", PageLyricDisplay);
    auto *visualisationsItem = addHeader(uiItem, "Visualisations");
    addChildPage(visualisationsItem, "Colours",  PageColours);
    addChildPage(visualisationsItem, "Spectrum", PageSpectrum);
    uiItem->setExpanded(true);
    visualisationsItem->setExpanded(true);

    addTopLevelPage("Library",   PageLibrary);
    addTopLevelPage("Shortcuts", PageShortcuts);

    root->addWidget(m_categoryList);

    auto *sep = new QFrame(this);
    sep->setFrameShape(QFrame::VLine);
    sep->setFrameShadow(QFrame::Sunken);
    root->addWidget(sep);

    m_stack = new QStackedWidget(this);
    root->addWidget(m_stack, 1);

    outer->addLayout(root, 1);

    buildPlaylistPage();      // index 0
    buildColoursPage();       // index 1
    buildSpectrumPage();      // index 2
    buildLibraryPage();       // index 3
    buildShortcutsPage();     // index 4
    buildGeneralPage();       // index 5
    buildPlaybackPage();      // index 6
    buildAlbumBrowserPage();  // index 7
    buildArtistListPage();    // index 8
    buildLyricDisplayPage();  // index 9

    connect(m_categoryList, &QTreeWidget::currentItemChanged, this,
            [this](QTreeWidgetItem *current, QTreeWidgetItem *) {
                if (!current) return;
                int page = current->data(0, Qt::UserRole).toInt();
                if (page >= 0) {
                    m_stack->setCurrentIndex(page);
                    QSettings s("MusicPlayer", "musicplayer");
                    s.setValue("settingsWindow/lastPage", page);
                }
            });
    m_categoryList->setCurrentItem(m_categoryList->topLevelItem(0));   // General

    // ── Global Ok / Apply / Cancel — applies every page's pending changes ──
    auto *bottomSep = new QFrame(this);
    bottomSep->setFrameShape(QFrame::HLine);
    bottomSep->setFrameShadow(QFrame::Sunken);
    outer->addWidget(bottomSep);

    auto *globalButtons = new QDialogButtonBox(
        QDialogButtonBox::Ok | QDialogButtonBox::Apply | QDialogButtonBox::Cancel, this);
    connect(globalButtons, &QDialogButtonBox::accepted, this, [this]{
        saveAllSettings();
        accept();
    });
    connect(globalButtons->button(QDialogButtonBox::Apply), &QPushButton::clicked, this, [this]{
        saveAllSettings();
    });
    connect(globalButtons, &QDialogButtonBox::rejected, this, &QDialog::reject);  // closes without reverting pending edits

    auto *bottomBar = new QHBoxLayout;
    bottomBar->setContentsMargins(12, 8, 12, 8);
    bottomBar->addWidget(globalButtons);
    outer->addLayout(bottomBar);

    loadSettings();
    loadColourSettings();
}

// ---------------------------------------------------------------------------
// Public API
// ---------------------------------------------------------------------------

// ---------------------------------------------------------------------------
// Global Apply/OK — saves every page's pending changes at once
// ---------------------------------------------------------------------------

void SettingsWindow::saveAllSettings()
{
    QSettings s("MusicPlayer", "musicplayer");

    // Playlist
    saveSettings();
    emit playlistSettingsChanged();

    // Colours
    saveColourSettings();
    s.setValue("background/animationsEnabled", m_bgAnimationsCheck->isChecked());
    s.setValue("background/stopMode", m_bgStopNotExposedCheck->isChecked() ? "notExposed" : "minimized");
    emit colourSettingsChanged();

    // Spectrum
    applySpectrumSettings();   // pushes values into m_spectrumWidget + calls its own saveSettings()
    s.setValue("spectrum/animationsEnabled", m_spectrumAnimationsCheck->isChecked());
    s.setValue("spectrum/stopMode", m_spectrumStopNotExposedCheck->isChecked() ? "notExposed" : "minimized");

    // Background + spectrum performance settings share one signal — fired
    // once here instead of once per page like before.
    emit performanceSettingsChanged();

    // Library — album variant grouping
    s.setValue("library/variantSuffixes", m_suffixEdit->toPlainText());
    s.setValue("library/groupVariants", m_groupVariantsCheck->isChecked());
    s.setValue("library/variantPrimary", m_variantPrimaryCombo->currentData().toString());
    QStringList variantPriority;
    for (int i = 0; i < m_variantDefaultPriorityList->count(); ++i)
        variantPriority << m_variantDefaultPriorityList->item(i)->data(Qt::UserRole).toString();
    s.setValue("library/variantDefaultPriority", variantPriority);
    emit variantGroupingSettingsChanged();

    // Artist list — sort normalization
    s.setValue("library/artistListStripThe", m_artistStripTheCheck->isChecked());
    s.setValue("library/artistListStripA",   m_artistStripACheck->isChecked());
    emit artistListSettingsChanged();

    // Lyric display — timing offsets
    s.setValue("lyrics/lineOffsetMs", m_lyricLineOffsetSpin->value());
    s.setValue("lyrics/wordOffsetMs", m_lyricWordOffsetSpin->value());
    emit lyricSettingsChanged();

    // Library — volume range
    s.setValue("volume/min", m_volMin->value());
    s.setValue("volume/max", m_volMax->value());
    s.setValue("volume/step", m_volStep->value());
    emit volumeSettingsChanged();

    // Library — ReplayGain
    s.setValue("replaygain/mode", m_rgModeCombo->currentData().toString());
    s.setValue("replaygain/preampWithRG",    m_rgPreampWithRG->value() / 10.0);
    s.setValue("replaygain/preampWithoutRG", m_rgPreampWithoutRG->value() / 10.0);
    emit replayGainSettingsChanged();

    // Last.fm — no dedicated signal, LastfmScrobbler just re-reads QSettings
    s.setValue("lastfm/enabled", m_lastfmEnabledCheck->isChecked());
    s.setValue("lastfm/nowPlaying", m_lastfmNowPlayingCheck->isChecked());
    s.setValue("lastfm/artistFormat", m_lastfmArtistFormat->text());
    s.setValue("lastfm/albumArtistFormat", m_lastfmAlbumArtistFormat->text());
    s.setValue("lastfm/albumFormat", m_lastfmAlbumFormat->text());
    s.setValue("lastfm/titleFormat", m_lastfmTitleFormat->text());
    s.setValue("lastfm/mbidFormat", m_lastfmMbidFormat->text());
    s.setValue("lastfm/skipFormat", m_lastfmSkipFormat->text());
    s.setValue("lastfm/apiKey", m_lastfmApiKeyEdit->text());
    s.setValue("lastfm/apiSecret", m_lastfmApiSecretEdit->text());
    if (m_lastfmScrobbler) m_lastfmScrobbler->loadSettings();

    // Library — status bar
    s.setValue("statusbar/visible", m_showStatusBarCheck->isChecked());
    emit statusBarSettingsChanged();

    // Library — multi-artist tagging (no signal: Scanner reads this fresh
    // at scan time, same pattern as variantSuffixes etc.)
    s.setValue("library/multiArtistSeparator", m_multiArtistSeparatorEdit->text());

    // Library — keyboard navigation (no signal: MainWindow re-reads this
    // QSettings key fresh each time Enter is pressed on an album)
    s.setValue("browser/enterAction", m_browserEnterActionCombo->currentData().toString());

    // Library — album browsing (no signal: MainWindow/AlbumGridView re-read
    // these QSettings keys fresh at click-time / drag-time)
    s.setValue("browser/singleClickLoadsPlaylist", m_singleClickLoadsPlaylistCheck->isChecked());
    s.setValue("browser/multiAlbumOrder", m_multiAlbumOrderCombo->currentData().toString());

    // Shortcuts
    saveShortcutSettings();
    emit shortcutsChanged();
}

static QTreeWidgetItem *findPageItem(QTreeWidgetItem *item, int page)
{
    if (item->data(0, Qt::UserRole).toInt() == page)
        return item;
    for (int i = 0; i < item->childCount(); ++i)
        if (QTreeWidgetItem *found = findPageItem(item->child(i), page))
            return found;
    return nullptr;
}

void SettingsWindow::openPage(Page page)
{
    refreshPerformanceCheckboxes();

    for (int i = 0; i < m_categoryList->topLevelItemCount(); ++i) {
        if (QTreeWidgetItem *found = findPageItem(m_categoryList->topLevelItem(i), static_cast<int>(page))) {
            for (QTreeWidgetItem *ancestor = found->parent(); ancestor; ancestor = ancestor->parent())
                ancestor->setExpanded(true);
            m_categoryList->setCurrentItem(found);
            break;
        }
    }

    show();
    raise();
    activateWindow();
}

void SettingsWindow::openLastPage()
{
    QSettings s("MusicPlayer", "musicplayer");
    int saved = s.value("settingsWindow/lastPage", static_cast<int>(PageGeneral)).toInt();
    if (saved < 0 || saved > static_cast<int>(PageLyricDisplay))
        saved = static_cast<int>(PageGeneral);   // corrupted/missing value — fall back to first-run default
    openPage(static_cast<Page>(saved));
}

// Re-reads the two animation toggles from QSettings so the checkboxes are
// correct even if the View menu (MainWindow) changed them since this
// dialog was last shown — these are now writable from two places, and this
// is the one function every path to opening the dialog goes through.
void SettingsWindow::refreshPerformanceCheckboxes()
{
    QSettings s("MusicPlayer", "musicplayer");
    m_bgAnimationsCheck->setChecked(s.value("background/animationsEnabled", true).toBool());
    m_spectrumAnimationsCheck->setChecked(s.value("spectrum/animationsEnabled", true).toBool());
}

void SettingsWindow::updateSwatches(const QHash<QString, QColor> &swatches)
{
    m_currentSwatches = swatches;
    refreshColourPage();
}

void SettingsWindow::setSpectrumWidget(SpectrumWidget *sw)
{
    m_spectrumWidget = sw;
    loadSpectrumSettings();
}

// static
QHash<QString, QString> SettingsWindow::loadThemeMap()
{
    QSettings s("MusicPlayer", "musicplayer");
    QHash<QString, QString> map;
    int n = s.beginReadArray("colours/mappings");
    if (n == 0) {
        s.endArray();
        for (const auto &p : k_defaultMappings)
            map.insert(p.first, p.second);
    } else {
        for (int i = 0; i < n; ++i) {
            s.setArrayIndex(i);
            map.insert(s.value("uiKey").toString(),
                       s.value("swatchName").toString());
        }
        s.endArray();
    }
    return map;
}

// ---------------------------------------------------------------------------
// Playlist page
// ---------------------------------------------------------------------------

void SettingsWindow::buildPlaylistPage()
{
    auto *page = new QWidget;
    auto *vbox = new QVBoxLayout(page);
    vbox->setContentsMargins(12, 12, 12, 12);

    auto *colGroup = new QGroupBox("Custom columns");
    auto *colVbox  = new QVBoxLayout(colGroup);

    m_columnTable = new QTableWidget(0, 4);
    m_columnTable->setHorizontalHeaderLabels({"Show", "Name", "Pattern", "Alignment"});
    m_columnTable->horizontalHeader()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
    m_columnTable->horizontalHeader()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
    m_columnTable->horizontalHeader()->setSectionResizeMode(2, QHeaderView::Stretch);
    m_columnTable->horizontalHeader()->setSectionResizeMode(3, QHeaderView::ResizeToContents);
    m_columnTable->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_columnTable->setAlternatingRowColors(true);
    m_columnTable->verticalHeader()->setVisible(false);
    colVbox->addWidget(m_columnTable);

    auto *colButtons = new QHBoxLayout;
    auto *addCol     = new QPushButton("Add column");
    auto *removeCol  = new QPushButton("Remove selected");
    colButtons->addWidget(addCol);
    colButtons->addWidget(removeCol);
    colButtons->addStretch();
    colVbox->addLayout(colButtons);

    auto *hint = new QLabel(
        "Available tags: %title% %artist% %album% %year% %genre% "
        "%track% %disc% %duration% %playcount% — plus any tag your files contain e.g. %composer%. "
        "%isplaying% is playlist-only and special: use as $if(%isplaying%,shown-if-playing,shown-otherwise).");
    hint->setWordWrap(true);
    hint->setStyleSheet("color: #888; font-size: 11px;");
    colVbox->addWidget(hint);
    vbox->addWidget(colGroup);

    auto *grpGroup = new QGroupBox("Custom grouping schemes");
    auto *grpVbox  = new QVBoxLayout(grpGroup);

    m_groupingTable = new QTableWidget(0, 2);
    m_groupingTable->setHorizontalHeaderLabels({"Name", "Pattern"});
    m_groupingTable->horizontalHeader()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
    m_groupingTable->horizontalHeader()->setSectionResizeMode(1, QHeaderView::Stretch);
    m_groupingTable->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_groupingTable->setAlternatingRowColors(true);
    m_groupingTable->verticalHeader()->setVisible(false);
    grpVbox->addWidget(m_groupingTable);

    auto *grpButtons = new QHBoxLayout;
    auto *addGrp     = new QPushButton("Add grouping");
    auto *removeGrp  = new QPushButton("Remove selected");
    grpButtons->addWidget(addGrp);
    grpButtons->addWidget(removeGrp);
    grpButtons->addStretch();
    grpVbox->addLayout(grpButtons);
    vbox->addWidget(grpGroup);   // was never added to the page layout — fixing alongside this edit

    auto *copyMenuGroup = new QGroupBox("Copy Menu");
    auto *copyMenuVbox  = new QVBoxLayout(copyMenuGroup);

    copyMenuVbox->addWidget(new QLabel("Fields shown at the top of the right-click Copy submenu, in order:"));
    m_copyMenuCoreFieldsEdit = new QPlainTextEdit;
    m_copyMenuCoreFieldsEdit->setFixedHeight(120);
    copyMenuVbox->addWidget(m_copyMenuCoreFieldsEdit);

    m_copyMenuShowAllTagsCheck = new QCheckBox("Display all tags");
    copyMenuVbox->addWidget(m_copyMenuShowAllTagsCheck);

    copyMenuVbox->addWidget(new QLabel("Tags to ignore (only applies when \"Display all tags\" is on):"));
    m_copyMenuIgnoredTagsEdit = new QPlainTextEdit;
    m_copyMenuIgnoredTagsEdit->setFixedHeight(70);
    copyMenuVbox->addWidget(m_copyMenuIgnoredTagsEdit);

    connect(m_copyMenuShowAllTagsCheck, &QCheckBox::toggled, this, [this](bool on){
        m_copyMenuIgnoredTagsEdit->setEnabled(on);
    });

    vbox->addWidget(copyMenuGroup);

    auto *selectionGroup = new QGroupBox("Selection");
    auto *selectionVbox  = new QVBoxLayout(selectionGroup);
    m_selectionFollowsPlaybackCheck = new QCheckBox("Selection follows playback");
    selectionVbox->addWidget(m_selectionFollowsPlaybackCheck);
    vbox->addWidget(selectionGroup);

    connect(addCol, &QPushButton::clicked, this, [this]{
        int row = m_columnTable->rowCount();
        m_columnTable->insertRow(row);
        m_columnTable->setCellWidget(row, 0, makeColumnShowCheckbox(true));
        m_columnTable->setItem(row, 1, new QTableWidgetItem("New Column"));
        m_columnTable->setItem(row, 2, new QTableWidgetItem("%title%"));
        auto *combo = new QComboBox;
        combo->addItems({"Left", "Center", "Right"});
        m_columnTable->setCellWidget(row, 3, combo);
    });
    connect(removeCol, &QPushButton::clicked, this, [this]{
        if (!m_columnTable->selectedItems().isEmpty())
            m_columnTable->removeRow(m_columnTable->currentRow());
    });
    connect(addGrp, &QPushButton::clicked, this, [this]{
        int row = m_groupingTable->rowCount();
        m_groupingTable->insertRow(row);
        m_groupingTable->setItem(row, 0, new QTableWidgetItem("New Grouping"));
        m_groupingTable->setItem(row, 1, new QTableWidgetItem("%album% (%year%)"));
    });
    connect(removeGrp, &QPushButton::clicked, this, [this]{
        if (!m_groupingTable->selectedItems().isEmpty())
            m_groupingTable->removeRow(m_groupingTable->currentRow());
    });

    auto *scrollArea = new QScrollArea;
    scrollArea->setWidget(page);
    scrollArea->setWidgetResizable(true);
    scrollArea->setFrameShape(QFrame::NoFrame);
    scrollArea->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_stack->addWidget(scrollArea);
}

// ---------------------------------------------------------------------------
// Colours page
// ---------------------------------------------------------------------------

void SettingsWindow::buildColoursPage()
{
    auto *page = new QWidget;
    auto *vbox = new QVBoxLayout(page);
    vbox->setContentsMargins(12, 12, 12, 12);
    vbox->setSpacing(12);

    m_bgAnimationsCheck = new QCheckBox("Enable animated background", page);
    {
        QSettings s("MusicPlayer", "musicplayer");
        m_bgAnimationsCheck->setChecked(s.value("background/animationsEnabled", true).toBool());
    }
    vbox->addWidget(m_bgAnimationsCheck);

    m_bgStopMinimizedCheck  = new QCheckBox("Stop background animation when minimised", page);
    m_bgStopNotExposedCheck = new QCheckBox("Stop background animation when not visible (covered or minimised)", page);
    {
        QSettings s("MusicPlayer", "musicplayer");
        QString mode = s.value("background/stopMode", "minimized").toString();
        m_bgStopMinimizedCheck->setChecked(mode != "notExposed");
        m_bgStopNotExposedCheck->setChecked(mode == "notExposed");
    }
    connect(m_bgStopMinimizedCheck, &QCheckBox::toggled, this, [this](bool on){
        if (on) m_bgStopNotExposedCheck->setChecked(false);
    });
    connect(m_bgStopNotExposedCheck, &QCheckBox::toggled, this, [this](bool on){
        if (on) m_bgStopMinimizedCheck->setChecked(false);
    });
    auto updateBgSubChecks = [this](bool enabled){
        m_bgStopMinimizedCheck->setEnabled(enabled);
        m_bgStopNotExposedCheck->setEnabled(enabled);
    };
    updateBgSubChecks(m_bgAnimationsCheck->isChecked());
    connect(m_bgAnimationsCheck, &QCheckBox::toggled, this, updateBgSubChecks);

    vbox->addWidget(m_bgStopMinimizedCheck);
    vbox->addWidget(m_bgStopNotExposedCheck);

    auto *palGroup = new QGroupBox("Current album palette");
    auto *palHBox  = new QHBoxLayout(palGroup);
    palHBox->setSpacing(6);

    for (const QString &name : k_swatchNames) {
        auto *col = new QVBoxLayout;
        col->setSpacing(3);
        auto *box = new QLabel;
        box->setFixedSize(48, 48);
        box->setStyleSheet("background: #333; border-radius: 4px;");
        box->setToolTip(name);
        m_paletteBoxes.append(box);
        auto *lbl = new QLabel(name);
        lbl->setAlignment(Qt::AlignCenter);
        lbl->setStyleSheet("font-size: 10px; color: #888;");
        lbl->setWordWrap(true);
        lbl->setFixedWidth(60);
        col->addWidget(box, 0, Qt::AlignHCenter);
        col->addWidget(lbl, 0, Qt::AlignHCenter);
        palHBox->addLayout(col);
    }
    palHBox->addStretch();
    vbox->addWidget(palGroup);

    auto *mapGroup = new QGroupBox("UI element colour mapping");
    auto *form     = new QFormLayout(mapGroup);
    form->setSpacing(10);

    for (const auto &kv : k_elementLabels) {
        auto *row = new QHBoxLayout;
        row->setSpacing(8);
        auto *swatchBox = new QLabel;
        swatchBox->setFixedSize(24, 24);
        swatchBox->setStyleSheet("background: #333; border-radius: 3px;");
        auto *combo = new QComboBox;
        combo->addItems(k_swatchNames);
        connect(combo, &QComboBox::currentTextChanged, this, [this, swatchBox](const QString &chosen){
            QColor c = m_currentSwatches.value(chosen);
            if (c.isValid())
                swatchBox->setStyleSheet(
                    QString("background: %1; border-radius: 3px;").arg(c.name()));
            else
                swatchBox->setStyleSheet("background: #333; border-radius: 3px;");
        });
        row->addWidget(swatchBox);
        row->addWidget(combo, 1);
        form->addRow(kv.second + ":", row);
        ElementRow er;
        er.uiKey     = kv.first;
        er.swatchBox = swatchBox;
        er.combo     = combo;
        m_elementRows.append(er);
    }
    vbox->addWidget(mapGroup);
    vbox->addStretch();

    m_stack->addWidget(page);
}

// ---------------------------------------------------------------------------
// Spectrum page
// ---------------------------------------------------------------------------

void SettingsWindow::buildSpectrumPage()
{
    auto *page  = new QWidget;
    auto *vbox  = new QVBoxLayout(page);
    vbox->setContentsMargins(12, 12, 12, 12);
    vbox->setSpacing(12);

    auto *perfGroup = new QGroupBox("Performance");
    auto *perfForm  = new QFormLayout(perfGroup);
    m_spectrumAnimationsCheck = new QCheckBox("Enable spectrum animation");
    {
        QSettings s("MusicPlayer", "musicplayer");
        m_spectrumAnimationsCheck->setChecked(s.value("spectrum/animationsEnabled", true).toBool());
    }
    perfForm->addRow(m_spectrumAnimationsCheck);
    vbox->addWidget(perfGroup);

    m_spectrumStopMinimizedCheck  = new QCheckBox("Stop spectrum when minimised");
    m_spectrumStopNotExposedCheck = new QCheckBox("Stop spectrum when not visible (covered or minimised)");
    {
        QSettings s("MusicPlayer", "musicplayer");
        QString mode = s.value("spectrum/stopMode", "minimized").toString();
        m_spectrumStopMinimizedCheck->setChecked(mode != "notExposed");
        m_spectrumStopNotExposedCheck->setChecked(mode == "notExposed");
    }
    connect(m_spectrumStopMinimizedCheck, &QCheckBox::toggled, this, [this](bool on){
        if (on) m_spectrumStopNotExposedCheck->setChecked(false);
    });
    connect(m_spectrumStopNotExposedCheck, &QCheckBox::toggled, this, [this](bool on){
        if (on) m_spectrumStopMinimizedCheck->setChecked(false);
    });
    auto updateSpecSubChecks = [this](bool enabled){
        m_spectrumStopMinimizedCheck->setEnabled(enabled);
        m_spectrumStopNotExposedCheck->setEnabled(enabled);
    };
    updateSpecSubChecks(m_spectrumAnimationsCheck->isChecked());
    connect(m_spectrumAnimationsCheck, &QCheckBox::toggled, this, updateSpecSubChecks);

    perfForm->addRow(m_spectrumStopMinimizedCheck);
    perfForm->addRow(m_spectrumStopNotExposedCheck);

    // ── Bars ─────────────────────────────────────────────────────────────────
    auto *barsGroup = new QGroupBox("Bars");
    auto *barsForm  = new QFormLayout(barsGroup);

    m_spBandCount = new QSpinBox;
    m_spBandCount->setRange(4, 512);
    m_spBandCount->setSuffix(" bands");
    barsForm->addRow("Band count:", m_spBandCount);

    m_spBarGapPx = new QSpinBox;
    m_spBarGapPx->setRange(0, 20);
    m_spBarGapPx->setSuffix(" px");
    barsForm->addRow("Gap between bars:", m_spBarGapPx);

    m_spAmplitudeScale = new QDoubleSpinBox;
    m_spAmplitudeScale->setRange(0.1, 5.0);
    m_spAmplitudeScale->setSingleStep(0.1);
    m_spAmplitudeScale->setDecimals(2);
    barsForm->addRow("Amplitude scale:", m_spAmplitudeScale);

    m_spFreqAmpScaleEnabled = new QCheckBox("Scale amplitude by frequency");
    m_spFreqAmpScaleEnabled->setToolTip("Boost treble or bass on the spectrum display");
    barsForm->addRow(m_spFreqAmpScaleEnabled);

    m_spFreqAmpScale = new QDoubleSpinBox;
    m_spFreqAmpScale->setRange(0.1, 10.0);
    m_spFreqAmpScale->setSingleStep(0.1);
    m_spFreqAmpScale->setDecimals(2);
    m_spFreqAmpScale->setToolTip(">1 boosts treble, <1 boosts bass");
    barsForm->addRow("Freq amplitude scale:", m_spFreqAmpScale);

    vbox->addWidget(barsGroup);

    // ── Motion ───────────────────────────────────────────────────────────────
    auto *motionGroup = new QGroupBox("Motion");
    auto *motionForm  = new QFormLayout(motionGroup);

    m_spBarLerpSpeed = new QDoubleSpinBox;
    m_spBarLerpSpeed->setRange(0.01, 1.0);
    m_spBarLerpSpeed->setSingleStep(0.01);
    m_spBarLerpSpeed->setDecimals(3);
    m_spBarLerpSpeed->setToolTip("How fast bars chase the incoming signal (0=frozen, 1=instant)");
    motionForm->addRow("Bar response speed:", m_spBarLerpSpeed);

    m_spTargetDecayRate = new QDoubleSpinBox;
    m_spTargetDecayRate->setRange(0.001, 0.5);
    m_spTargetDecayRate->setSingleStep(0.001);
    m_spTargetDecayRate->setDecimals(4);
    m_spTargetDecayRate->setToolTip("How fast the target magnitude falls each timer tick");
    motionForm->addRow("Bar decay rate:", m_spTargetDecayRate);

    m_spFrameRate = new QSpinBox;
    m_spFrameRate->setRange(10, 360);
    m_spFrameRate->setSuffix(" Hz");
    m_spFrameRate->setToolTip("Decay timer rate — match your monitor refresh rate");
    motionForm->addRow("Frame rate:", m_spFrameRate);

    vbox->addWidget(motionGroup);

    // ── Peak dot ─────────────────────────────────────────────────────────────
    auto *peakGroup = new QGroupBox("Peak dot");
    auto *peakForm  = new QFormLayout(peakGroup);

    m_spShowPeaks = new QCheckBox("Show peak dots");
    peakForm->addRow(m_spShowPeaks);

    m_spFreqDecayScaleEnabled = new QCheckBox("Scale decay by frequency");
    m_spFreqDecayScaleEnabled->setToolTip("Bass bands decay faster, treble bands decay slower");
    peakForm->addRow(m_spFreqDecayScaleEnabled);

    m_spFreqDecayScale = new QDoubleSpinBox;
    m_spFreqDecayScale->setRange(1.0, 20.0);
    m_spFreqDecayScale->setSingleStep(0.5);
    m_spFreqDecayScale->setDecimals(1);
    m_spFreqDecayScale->setToolTip("How much faster bass decays vs treble (1.0 = no difference)");
    peakForm->addRow("Bass decay multiplier:", m_spFreqDecayScale);

    m_spPeakDecayRate = new QDoubleSpinBox;
    m_spPeakDecayRate->setRange(0.001, 0.5);
    m_spPeakDecayRate->setSingleStep(0.001);
    m_spPeakDecayRate->setDecimals(4);
    peakForm->addRow("Peak decay rate:", m_spPeakDecayRate);

    m_spPeakDotHeightPx = new QSpinBox;
    m_spPeakDotHeightPx->setRange(1, 20);
    m_spPeakDotHeightPx->setSuffix(" px");
    peakForm->addRow("Peak dot height:", m_spPeakDotHeightPx);

    m_spPeakDotOffsetPx = new QDoubleSpinBox;
    m_spPeakDotOffsetPx->setRange(0.0, 20.0);
    m_spPeakDotOffsetPx->setSingleStep(0.5);
    m_spPeakDotOffsetPx->setSuffix(" px");
    peakForm->addRow("Peak dot offset:", m_spPeakDotOffsetPx);

    m_spPeakDotMinMag = new QDoubleSpinBox;
    m_spPeakDotMinMag->setRange(0.0, 1.0);
    m_spPeakDotMinMag->setSingleStep(0.001);
    m_spPeakDotMinMag->setDecimals(4);
    m_spPeakDotMinMag->setToolTip("Minimum magnitude before the peak dot is drawn");
    peakForm->addRow("Peak dot threshold:", m_spPeakDotMinMag);

    vbox->addWidget(peakGroup);

    // ── Gradient ─────────────────────────────────────────────────────────────
    auto *gradGroup = new QGroupBox("Gradient");
    auto *gradForm  = new QFormLayout(gradGroup);

    m_spGradientMidPoint = new QDoubleSpinBox;
    m_spGradientMidPoint->setRange(0.0, 1.0);
    m_spGradientMidPoint->setSingleStep(0.05);
    m_spGradientMidPoint->setDecimals(2);
    m_spGradientMidPoint->setToolTip("Position of the middle colour stop (0=bottom, 1=top)");
    gradForm->addRow("Mid-stop position:", m_spGradientMidPoint);

    m_spGradientMidLighter = new QSpinBox;
    m_spGradientMidLighter->setRange(100, 300);
    m_spGradientMidLighter->setToolTip("lighter() factor at the gradient midpoint");
    gradForm->addRow("Mid brightness:", m_spGradientMidLighter);

    m_spGradientTopLighter = new QSpinBox;
    m_spGradientTopLighter->setRange(100, 300);
    m_spGradientTopLighter->setToolTip("lighter() factor at the top of the gradient");
    gradForm->addRow("Top brightness:", m_spGradientTopLighter);

    vbox->addWidget(gradGroup);
    vbox->addStretch();

    // ── Restore defaults ────────────────────────────────────────────────────
    // Resets these fields in the UI only; nothing is written to disk until
    // the dialog's global Apply/OK is clicked.
    auto *restoreRow = new QHBoxLayout;
    restoreRow->addStretch();
    auto *restoreBtn = new QPushButton("Restore Spectrum Defaults");
    restoreRow->addWidget(restoreBtn);
    vbox->addLayout(restoreRow);

    connect(restoreBtn, &QPushButton::clicked, this, [this]{
        m_spBandCount->setValue(128);
        m_spBarGapPx->setValue(1);
        m_spBarLerpSpeed->setValue(0.15);
        m_spTargetDecayRate->setValue(0.008);
        m_spFrameRate->setValue(165);
        m_spShowPeaks->setChecked(false);
        m_spFreqDecayScaleEnabled->setChecked(false);
        m_spFreqDecayScale->setValue(3.0);
        m_spAmplitudeScale->setValue(1.0);
        m_spPeakDecayRate->setValue(0.008);
        m_spPeakDotHeightPx->setValue(2);
        m_spPeakDotOffsetPx->setValue(2.0);
        m_spPeakDotMinMag->setValue(0.01);
        m_spGradientMidPoint->setValue(0.6);
        m_spGradientMidLighter->setValue(130);
        m_spGradientTopLighter->setValue(180);
        m_spFreqAmpScaleEnabled->setChecked(false);
        m_spFreqAmpScale->setValue(2.0);
    });

    auto *scrollArea = new QScrollArea;
    scrollArea->setWidget(page);
    scrollArea->setWidgetResizable(true);
    scrollArea->setFrameShape(QFrame::NoFrame);
    scrollArea->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_stack->addWidget(scrollArea);
}
void SettingsWindow::buildLibraryPage()
{
    auto *page = new QWidget;
    auto *vbox = new QVBoxLayout(page);
    vbox->setContentsMargins(12, 12, 12, 12);
    vbox->setSpacing(12);

    auto *folderGroup = new QGroupBox("Music library folder");
    auto *folderVbox  = new QVBoxLayout(folderGroup);

    QSettings s("MusicPlayer", "musicplayer");
    QString saved = s.value("library/folder", "").toString();

    m_libraryFolderLabel = new QLabel(saved.isEmpty() ? "(not set)" : saved);
    m_libraryFolderLabel->setWordWrap(true);
    m_libraryFolderLabel->setStyleSheet("color: #aaa; font-size: 11px;");
    folderVbox->addWidget(m_libraryFolderLabel);

    auto *chooseFolderBtn = new QPushButton("Choose folder and do full rescan…");
    folderVbox->addWidget(chooseFolderBtn);
    vbox->addWidget(folderGroup);

    auto *scanGroup = new QGroupBox("Scan");
    auto *scanVbox  = new QVBoxLayout(scanGroup);

    auto *hardBtn = new QPushButton("Full rescan (wipes and rebuilds library)");
    auto *softBtn = new QPushButton("Soft refresh (add new / update changed files only)");
    scanVbox->addWidget(hardBtn);
    scanVbox->addWidget(softBtn);
    vbox->addWidget(scanGroup);

    auto *multiArtistGroup = new QGroupBox("Multi-artist tagging");
    auto *multiArtistVbox  = new QVBoxLayout(multiArtistGroup);

    auto *sepRow = new QHBoxLayout;
    sepRow->addWidget(new QLabel("Separator between multiple artists in the Artist tag:"));
    m_multiArtistSeparatorEdit = new QLineEdit;
    m_multiArtistSeparatorEdit->setFixedWidth(80);
    QSettings mas("MusicPlayer", "musicplayer");
    m_multiArtistSeparatorEdit->setText(mas.value("library/multiArtistSeparator", ";").toString());
    sepRow->addWidget(m_multiArtistSeparatorEdit);
    sepRow->addStretch();
    multiArtistVbox->addLayout(sepRow);

    auto *multiArtistHint = new QLabel(
        "e.g. \";\", \"/\", \"//\", or \", \" — an Artist tag of \"A; B\" becomes two "
        "separately-browsable artists, A and B. Requires a full rescan to apply to "
        "already-scanned files.");
    multiArtistHint->setWordWrap(true);
    multiArtistHint->setStyleSheet("color: #888; font-size: 11px;");
    multiArtistVbox->addWidget(multiArtistHint);

    vbox->addWidget(multiArtistGroup);

    m_libraryScanStatusLabel = new QLabel("", page);
    m_libraryScanStatusLabel->setStyleSheet("color: #aaa; font-size: 11px;");
    vbox->addWidget(m_libraryScanStatusLabel);

    vbox->addStretch();

    auto *scrollArea = new QScrollArea;
    scrollArea->setWidget(page);
    scrollArea->setWidgetResizable(true);
    scrollArea->setFrameShape(QFrame::NoFrame);
    scrollArea->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_stack->addWidget(scrollArea);

    // ── Connections ──────────────────────────────────────────────────────────
    connect(chooseFolderBtn, &QPushButton::clicked,
            this, &SettingsWindow::chooseLibraryFolderAndFullRescan);
    connect(hardBtn, &QPushButton::clicked,
            this, &SettingsWindow::fullRescanSavedFolder);
    connect(softBtn, &QPushButton::clicked,
            this, &SettingsWindow::softRefreshSavedFolder);
}

void SettingsWindow::buildGeneralPage()
{
    auto *page = new QWidget;
    auto *vbox = new QVBoxLayout(page);
    vbox->setContentsMargins(12, 12, 12, 12);
    vbox->setSpacing(12);

    auto *statusBarGroup = new QGroupBox("Status bar");
    auto *statusBarVbox  = new QVBoxLayout(statusBarGroup);

    m_showStatusBarCheck = new QCheckBox(
        "Show status bar (playback state, time, format, ReplayGain)");
    QSettings sbs("MusicPlayer", "musicplayer");
    m_showStatusBarCheck->setChecked(sbs.value("statusbar/visible", true).toBool());
    statusBarVbox->addWidget(m_showStatusBarCheck);

    vbox->addWidget(statusBarGroup);
    vbox->addStretch();

    auto *scrollArea = new QScrollArea;
    scrollArea->setWidget(page);
    scrollArea->setWidgetResizable(true);
    scrollArea->setFrameShape(QFrame::NoFrame);
    scrollArea->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_stack->addWidget(scrollArea);
}

void SettingsWindow::buildPlaybackPage()
{
    auto *page = new QWidget;
    auto *vbox = new QVBoxLayout(page);
    vbox->setContentsMargins(12, 12, 12, 12);
    vbox->setSpacing(12);

    auto *volGroup = new QGroupBox("Volume");
    auto *volForm  = new QFormLayout(volGroup);

    m_volMin = new QDoubleSpinBox;
    m_volMin->setRange(0.0, 100.0);
    m_volMin->setDecimals(1);
    m_volMin->setSingleStep(0.5);
    m_volMin->setSuffix("%");
    volForm->addRow("Minimum volume:", m_volMin);

    m_volMax = new QDoubleSpinBox;
    m_volMax->setRange(0.0, 100.0);
    m_volMax->setDecimals(1);
    m_volMax->setSingleStep(0.5);
    m_volMax->setSuffix("%");
    volForm->addRow("Maximum volume:", m_volMax);

    m_volStep = new QDoubleSpinBox;
    m_volStep->setRange(0.1, 50.0);
    m_volStep->setDecimals(1);
    m_volStep->setSingleStep(0.1);
    m_volStep->setSuffix("%");
    volForm->addRow("Volume step (shortcut):", m_volStep);

    QSettings vs("MusicPlayer", "musicplayer");
    m_volMin->setValue(vs.value("volume/min", 0.0).toDouble());
    m_volMax->setValue(vs.value("volume/max", 100.0).toDouble());
    m_volStep->setValue(vs.value("volume/step", 5.0).toDouble());

    vbox->addWidget(volGroup);

    auto *rgGroup = new QGroupBox("ReplayGain");
    auto *rgForm  = new QFormLayout(rgGroup);

    m_rgModeCombo = new QComboBox;
    m_rgModeCombo->addItem("None",           "none");
    m_rgModeCombo->addItem("Album",          "album");
    m_rgModeCombo->addItem("Track",          "track");
    m_rgModeCombo->addItem("Playlist Order", "playlist");
    rgForm->addRow("Source mode:", m_rgModeCombo);

    auto *withRgRow = new QHBoxLayout;
    m_rgPreampWithRG = new QSlider(Qt::Horizontal);
    m_rgPreampWithRG->setRange(-150, 150);   // tenths of a dB
    m_rgPreampWithRGLabel = new QLabel("0.0 dB");
    m_rgPreampWithRGLabel->setFixedWidth(56);
    connect(m_rgPreampWithRG, &QSlider::valueChanged, this, [this](int v){
        m_rgPreampWithRGLabel->setText(QString::number(v / 10.0, 'f', 1) + " dB");
    });
    withRgRow->addWidget(m_rgPreampWithRG, 1);
    withRgRow->addWidget(m_rgPreampWithRGLabel);
    rgForm->addRow("Preamp (with RG info):", withRgRow);

    auto *withoutRgRow = new QHBoxLayout;
    m_rgPreampWithoutRG = new QSlider(Qt::Horizontal);
    m_rgPreampWithoutRG->setRange(-150, 150);
    m_rgPreampWithoutRGLabel = new QLabel("0.0 dB");
    m_rgPreampWithoutRGLabel->setFixedWidth(56);
    connect(m_rgPreampWithoutRG, &QSlider::valueChanged, this, [this](int v){
        m_rgPreampWithoutRGLabel->setText(QString::number(v / 10.0, 'f', 1) + " dB");
    });
    withoutRgRow->addWidget(m_rgPreampWithoutRG, 1);
    withoutRgRow->addWidget(m_rgPreampWithoutRGLabel);
    rgForm->addRow("Preamp (without RG info):", withoutRgRow);

    QSettings rgs("MusicPlayer", "musicplayer");
    int modeIdx = m_rgModeCombo->findData(rgs.value("replaygain/mode", "none").toString());
    m_rgModeCombo->setCurrentIndex(modeIdx >= 0 ? modeIdx : 0);
    m_rgPreampWithRG->setValue(qRound(rgs.value("replaygain/preampWithRG", 0.0).toDouble() * 10.0));
    m_rgPreampWithoutRG->setValue(qRound(rgs.value("replaygain/preampWithoutRG", 0.0).toDouble() * 10.0));

    vbox->addWidget(rgGroup);

    auto *lastfmGroup = new QGroupBox("Last.fm Scrobbling");
    auto *lastfmVbox  = new QVBoxLayout(lastfmGroup);

    m_lastfmKeysContainer = new QWidget;
    auto *lastfmKeysVbox = new QVBoxLayout(m_lastfmKeysContainer);
    lastfmKeysVbox->setContentsMargins(0, 0, 0, 0);

    auto *lastfmKeysForm = new QFormLayout;
    m_lastfmApiKeyEdit    = new QLineEdit;
    m_lastfmApiSecretEdit = new QLineEdit;
    m_lastfmApiSecretEdit->setEchoMode(QLineEdit::Password);
    lastfmKeysForm->addRow("API Key:", m_lastfmApiKeyEdit);
    lastfmKeysForm->addRow("Shared Secret:", m_lastfmApiSecretEdit);
    lastfmKeysVbox->addLayout(lastfmKeysForm);

    auto *keysHint = new QLabel(
        "Register a free app at last.fm/api/account/create to get these. "
        "Stored only in your local config file — never in the repo.");
    keysHint->setWordWrap(true);
    keysHint->setStyleSheet("color: #888; font-size: 11px;");
    lastfmKeysVbox->addWidget(keysHint);

    lastfmVbox->addWidget(m_lastfmKeysContainer);

    auto *authRow = new QHBoxLayout;
    m_lastfmAuthStatusLabel = new QLabel("Not connected");
    m_lastfmAuthStatusLabel->setStyleSheet("color: #aaa;");
    m_lastfmAuthBtn    = new QPushButton("Request authorization");
    m_lastfmConfirmBtn = new QPushButton("I've authorized — get session");
    m_lastfmConfirmBtn->setEnabled(false);
    authRow->addWidget(m_lastfmAuthStatusLabel, 1);
    authRow->addWidget(m_lastfmAuthBtn);
    authRow->addWidget(m_lastfmConfirmBtn);
    m_lastfmSignOutBtn = new QPushButton("Sign out");
    m_lastfmSignOutBtn->setEnabled(false);   // set correctly once setLastfmScrobbler() knows real state
    authRow->addWidget(m_lastfmSignOutBtn);
    lastfmVbox->addLayout(authRow);

    m_lastfmEnabledCheck    = new QCheckBox("Enable scrobbling");
    m_lastfmNowPlayingCheck = new QCheckBox("Send Now Playing notifications");
    lastfmVbox->addWidget(m_lastfmEnabledCheck);
    lastfmVbox->addWidget(m_lastfmNowPlayingCheck);

    auto *lastfmFieldsForm = new QFormLayout;
    m_lastfmArtistFormat      = new QLineEdit;
    m_lastfmAlbumArtistFormat = new QLineEdit;
    m_lastfmAlbumFormat       = new QLineEdit;
    m_lastfmTitleFormat       = new QLineEdit;
    m_lastfmMbidFormat        = new QLineEdit;
    lastfmFieldsForm->addRow("Artist:",       m_lastfmArtistFormat);
    lastfmFieldsForm->addRow("Album Artist:", m_lastfmAlbumArtistFormat);
    lastfmFieldsForm->addRow("Album:",        m_lastfmAlbumFormat);
    lastfmFieldsForm->addRow("Title:",        m_lastfmTitleFormat);
    lastfmFieldsForm->addRow("MusicBrainz:",  m_lastfmMbidFormat);
    lastfmVbox->addLayout(lastfmFieldsForm);

    lastfmVbox->addWidget(new QLabel("Skip submission when this evaluates non-empty:"));
    m_lastfmSkipFormat = new QLineEdit;
    lastfmVbox->addWidget(m_lastfmSkipFormat);

    QSettings lfs("MusicPlayer", "musicplayer");
    m_lastfmEnabledCheck->setChecked(lfs.value("lastfm/enabled", false).toBool());
    m_lastfmNowPlayingCheck->setChecked(lfs.value("lastfm/nowPlaying", true).toBool());
    m_lastfmArtistFormat->setText(lfs.value("lastfm/artistFormat", "%artist%").toString());
    m_lastfmAlbumArtistFormat->setText(lfs.value("lastfm/albumArtistFormat", "%albumartist%").toString());
    m_lastfmAlbumFormat->setText(lfs.value("lastfm/albumFormat", "%album%").toString());
    m_lastfmTitleFormat->setText(lfs.value("lastfm/titleFormat", "%title%").toString());
    m_lastfmMbidFormat->setText(lfs.value("lastfm/mbidFormat", "%musicbrainz_trackid%").toString());
    m_lastfmSkipFormat->setText(lfs.value("lastfm/skipFormat", "").toString());
    m_lastfmApiKeyEdit->setText(lfs.value("lastfm/apiKey", "").toString());
    m_lastfmApiSecretEdit->setText(lfs.value("lastfm/apiSecret", "").toString());

    vbox->addWidget(lastfmGroup);

    vbox->addStretch();

    auto *scrollArea = new QScrollArea;
    scrollArea->setWidget(page);
    scrollArea->setWidgetResizable(true);
    scrollArea->setFrameShape(QFrame::NoFrame);
    scrollArea->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_stack->addWidget(scrollArea);
}

void SettingsWindow::buildAlbumBrowserPage()
{
    auto *page = new QWidget;
    auto *vbox = new QVBoxLayout(page);
    vbox->setContentsMargins(12, 12, 12, 12);
    vbox->setSpacing(12);

    auto *suffixGroup = new QGroupBox("Album variant grouping");
    auto *suffixVbox  = new QVBoxLayout(suffixGroup);

    m_groupVariantsCheck = new QCheckBox("Group album variants together");
    suffixVbox->addWidget(m_groupVariantsCheck);

    auto *primaryRow = new QHBoxLayout;
    primaryRow->addWidget(new QLabel("Position grouped album using:"));
    m_variantPrimaryCombo = new QComboBox;
    m_variantPrimaryCombo->addItem("First (original) release",  "first");
    m_variantPrimaryCombo->addItem("Last (most recent) release", "last");
    primaryRow->addWidget(m_variantPrimaryCombo, 1);
    suffixVbox->addLayout(primaryRow);

    auto *primaryHint = new QLabel(
        "Only affects sort position — e.g. lets a remaster slot in at its original "
        "release date instead of the reissue date. What's actually shown and played "
        "is controlled by \"Default variant\" below.");
    primaryHint->setWordWrap(true);
    primaryHint->setStyleSheet("color: #888; font-size: 11px;");
    suffixVbox->addWidget(primaryHint);

    auto *suffixHint = new QLabel(
        "One suffix per line. Albums whose titles differ only by these suffixes "
        "(in brackets) will be grouped together, e.g. \"Deluxe\", \"Instrumental\".");
    suffixHint->setWordWrap(true);
    suffixHint->setStyleSheet("color: #888; font-size: 11px;");
    suffixVbox->addWidget(suffixHint);

    m_suffixEdit = new QPlainTextEdit;
    m_suffixEdit->setFixedHeight(120);
    QSettings qs("MusicPlayer", "musicplayer");
    m_suffixEdit->setPlainText(qs.value("library/variantSuffixes",
                                        "Deluxe\nDeluxe Edition\nDeluxe Version\nInstrumental\nAcoustic\n"
                                        "Acoustic Version\nBonus Track Edition\nRemastered\nRemaster\n"
                                        "Anniversary Edition\nExpanded Edition\nSpecial Edition").toString());
    suffixVbox->addWidget(m_suffixEdit);

    auto *defaultLabel = new QLabel("Default variant (shown and played) — drag to rank, top wins:");
    suffixVbox->addWidget(defaultLabel);

    auto *defaultRow = new QHBoxLayout;
    m_variantDefaultPriorityList = new QListWidget;
    m_variantDefaultPriorityList->setDragDropMode(QAbstractItemView::InternalMove);
    m_variantDefaultPriorityList->setSelectionMode(QAbstractItemView::SingleSelection);
    m_variantDefaultPriorityList->setFixedHeight(140);
    defaultRow->addWidget(m_variantDefaultPriorityList, 1);

    auto *priorityBtnCol = new QVBoxLayout;
    m_variantPriorityUpBtn   = new QPushButton("▲");
    m_variantPriorityDownBtn = new QPushButton("▼");
    m_variantPriorityUpBtn->setFixedWidth(28);
    m_variantPriorityDownBtn->setFixedWidth(28);
    priorityBtnCol->addWidget(m_variantPriorityUpBtn);
    priorityBtnCol->addWidget(m_variantPriorityDownBtn);
    priorityBtnCol->addStretch();
    defaultRow->addLayout(priorityBtnCol);
    suffixVbox->addLayout(defaultRow);

    connect(m_variantPriorityUpBtn, &QPushButton::clicked, this, [this]{
        int row = m_variantDefaultPriorityList->currentRow();
        if (row <= 0) return;
        QListWidgetItem *item = m_variantDefaultPriorityList->takeItem(row);
        m_variantDefaultPriorityList->insertItem(row - 1, item);
        m_variantDefaultPriorityList->setCurrentRow(row - 1);
    });
    connect(m_variantPriorityDownBtn, &QPushButton::clicked, this, [this]{
        int row = m_variantDefaultPriorityList->currentRow();
        if (row < 0 || row >= m_variantDefaultPriorityList->count() - 1) return;
        QListWidgetItem *item = m_variantDefaultPriorityList->takeItem(row);
        m_variantDefaultPriorityList->insertItem(row + 1, item);
        m_variantDefaultPriorityList->setCurrentRow(row + 1);
    });

    auto *defaultHint = new QLabel(
        "\"Original\" is the un-suffixed release. For each album, the highest-ranked "
        "entry that actually exists is shown and played — lower entries only matter "
        "when higher ones aren't present. Right-click an album any time to override.");
    defaultHint->setWordWrap(true);
    defaultHint->setStyleSheet("color: #888; font-size: 11px;");
    suffixVbox->addWidget(defaultHint);

    // Seed from the saved order, then reconcile against the suffix box
    // above: drops entries for suffixes no longer present, appends any new
    // ones, and inserts "Original" if this is the very first run. Runs
    // again live below whenever the suffix text changes.
    QStringList savedPriority = qs.value("library/variantDefaultPriority").toStringList();
    for (const QString &token : savedPriority) {
        QString label = (token == Database::kOriginalToken) ? "Original" : token;
        auto *item = new QListWidgetItem(label);
        item->setData(Qt::UserRole, token);
        m_variantDefaultPriorityList->addItem(item);
    }
    reconcileVariantPriorityList();
    connect(m_suffixEdit, &QPlainTextEdit::textChanged, this, &SettingsWindow::reconcileVariantPriorityList);

    m_groupVariantsCheck->setChecked(qs.value("library/groupVariants", true).toBool());
    int primaryIdx = m_variantPrimaryCombo->findData(qs.value("library/variantPrimary", "last").toString());
    m_variantPrimaryCombo->setCurrentIndex(primaryIdx >= 0 ? primaryIdx : 0);

    auto updateVariantSubControls = [this](bool enabled){
        m_variantPrimaryCombo->setEnabled(enabled);
        m_suffixEdit->setEnabled(enabled);
        m_variantDefaultPriorityList->setEnabled(enabled);
        m_variantPriorityUpBtn->setEnabled(enabled);
        m_variantPriorityDownBtn->setEnabled(enabled);
    };
    updateVariantSubControls(m_groupVariantsCheck->isChecked());
    connect(m_groupVariantsCheck, &QCheckBox::toggled, this, updateVariantSubControls);

    vbox->addWidget(suffixGroup);

    auto *albumBrowseGroup = new QGroupBox("Album Browsing");
    auto *albumBrowseVbox  = new QVBoxLayout(albumBrowseGroup);

    m_singleClickLoadsPlaylistCheck = new QCheckBox("Single-click loads album into playlist");
    QSettings scs("MusicPlayer", "musicplayer");
    m_singleClickLoadsPlaylistCheck->setChecked(
        scs.value("browser/singleClickLoadsPlaylist", true).toBool());
    albumBrowseVbox->addWidget(m_singleClickLoadsPlaylistCheck);

    auto *multiOrderRow = new QHBoxLayout;
    multiOrderRow->addWidget(new QLabel("When adding multiple albums to the playlist, order by:"));
    m_multiAlbumOrderCombo = new QComboBox;
    m_multiAlbumOrderCombo->addItem("On-screen order", "onscreen");
    m_multiAlbumOrderCombo->addItem("Order selected",  "selectionOrder");
    m_multiAlbumOrderCombo->addItem("Alphabetical",    "alpha");
    m_multiAlbumOrderCombo->addItem("Year",            "year");
    multiOrderRow->addWidget(m_multiAlbumOrderCombo, 1);
    albumBrowseVbox->addLayout(multiOrderRow);

    QString savedOrder = scs.value("browser/multiAlbumOrder", "year").toString();
    int orderIdx = m_multiAlbumOrderCombo->findData(savedOrder);
    m_multiAlbumOrderCombo->setCurrentIndex(orderIdx >= 0 ? orderIdx : 0);

    vbox->addWidget(albumBrowseGroup);

    auto *keyNavGroup = new QGroupBox("Keyboard navigation");
    auto *keyNavVbox  = new QVBoxLayout(keyNavGroup);

    keyNavVbox->addWidget(new QLabel("Pressing Enter on a focused album:"));

    m_browserEnterActionCombo = new QComboBox;
    m_browserEnterActionCombo->addItem("Load && play (like double-click)", "playAndLoad");
    m_browserEnterActionCombo->addItem("Load only (like single-click)",    "loadOnly");
    m_browserEnterActionCombo->addItem("Append to playlist",               "append");
    keyNavVbox->addWidget(m_browserEnterActionCombo);

    QSettings kns("MusicPlayer", "musicplayer");
    QString savedAction = kns.value("browser/enterAction", "playAndLoad").toString();
    int actionIdx = m_browserEnterActionCombo->findData(savedAction);
    m_browserEnterActionCombo->setCurrentIndex(actionIdx >= 0 ? actionIdx : 0);

    vbox->addWidget(keyNavGroup);
    vbox->addStretch();

    auto *scrollArea = new QScrollArea;
    scrollArea->setWidget(page);
    scrollArea->setWidgetResizable(true);
    scrollArea->setFrameShape(QFrame::NoFrame);
    scrollArea->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_stack->addWidget(scrollArea);
}


// Keeps m_variantDefaultPriorityList in sync with the current suffix
// textbox: entries for suffixes the user has removed are dropped (existing
// relative order of everything else preserved), entries for newly-added
// suffixes are appended at the bottom, and "Original" is force-inserted at
// the top only if the list is completely empty (first-ever run — nothing
// else should ever remove it since it's not a suffix the user can delete).
void SettingsWindow::reconcileVariantPriorityList()
{
    QStringList currentSuffixes;
    for (const QString &line : m_suffixEdit->toPlainText().split('\n', Qt::SkipEmptyParts))
        if (!line.trimmed().isEmpty())
            currentSuffixes << line.trimmed();

    QStringList existingOrder;
    for (int i = 0; i < m_variantDefaultPriorityList->count(); ++i)
        existingOrder << m_variantDefaultPriorityList->item(i)->data(Qt::UserRole).toString();

    QStringList newOrder;
    for (const QString &token : existingOrder) {
        if (token == Database::kOriginalToken || currentSuffixes.contains(token, Qt::CaseInsensitive))
            newOrder << token;
    }
    if (!newOrder.contains(Database::kOriginalToken))
        newOrder.prepend(Database::kOriginalToken);
    for (const QString &suffix : currentSuffixes)
        if (!newOrder.contains(suffix, Qt::CaseInsensitive))
            newOrder << suffix;

    m_variantDefaultPriorityList->clear();
    for (const QString &token : newOrder) {
        QString label = (token == Database::kOriginalToken) ? "Original" : token;
        auto *item = new QListWidgetItem(label);
        item->setData(Qt::UserRole, token);
        m_variantDefaultPriorityList->addItem(item);
    }
}


void SettingsWindow::buildArtistListPage()
{
    auto *page = new QWidget;
    auto *vbox = new QVBoxLayout(page);
    vbox->setContentsMargins(12, 12, 12, 12);
    vbox->setSpacing(12);

    auto *sortGroup = new QGroupBox("Sorting");
    auto *sortVbox  = new QVBoxLayout(sortGroup);

    m_artistStripTheCheck = new QCheckBox("Ignore leading \"The\" when sorting");
    sortVbox->addWidget(m_artistStripTheCheck);

    m_artistStripACheck = new QCheckBox("Ignore leading \"A\" when sorting");
    sortVbox->addWidget(m_artistStripACheck);

    auto *hint = new QLabel(
        "Affects sort order only — artist names are still shown in full, "
        "e.g. \"The Beatles\" sorts under \"B\" instead of \"T\". Applies to "
        "the Album Artist and Artist columns in the Browser panel.");
    hint->setWordWrap(true);
    hint->setStyleSheet("color: #888; font-size: 11px;");
    sortVbox->addWidget(hint);

    QSettings qs("MusicPlayer", "musicplayer");
    m_artistStripTheCheck->setChecked(qs.value("library/artistListStripThe", false).toBool());
    m_artistStripACheck->setChecked(qs.value("library/artistListStripA", false).toBool());

    vbox->addWidget(sortGroup);
    vbox->addStretch();

    auto *scrollArea = new QScrollArea;
    scrollArea->setWidget(page);
    scrollArea->setWidgetResizable(true);
    scrollArea->setFrameShape(QFrame::NoFrame);
    scrollArea->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_stack->addWidget(scrollArea);
}

void SettingsWindow::buildLyricDisplayPage()
{
    auto *page = new QWidget;
    auto *vbox = new QVBoxLayout(page);
    vbox->setContentsMargins(12, 12, 12, 12);
    vbox->setSpacing(12);

    auto *timingGroup = new QGroupBox("Synced lyric timing");
    auto *timingForm  = new QFormLayout(timingGroup);

    m_lyricLineOffsetSpin = new QSpinBox;
    m_lyricLineOffsetSpin->setRange(-10000, 10000);
    m_lyricLineOffsetSpin->setSingleStep(50);
    m_lyricLineOffsetSpin->setSuffix(" ms");
    timingForm->addRow("Line offset:", m_lyricLineOffsetSpin);

    m_lyricWordOffsetSpin = new QSpinBox;
    m_lyricWordOffsetSpin->setRange(-10000, 10000);
    m_lyricWordOffsetSpin->setSingleStep(50);
    m_lyricWordOffsetSpin->setSuffix(" ms");
    timingForm->addRow("Word offset (eLRC):", m_lyricWordOffsetSpin);

    auto *hint = new QLabel(
        "Positive values highlight lyrics earlier; negative values highlight them "
        "later. Line offset applies to all synced lyrics; word offset only applies "
        "to eLRC files with word timestamps.");
    hint->setWordWrap(true);
    hint->setStyleSheet("color: #888; font-size: 11px;");
    timingForm->addRow(hint);

    vbox->addWidget(timingGroup);
    vbox->addStretch();

    QSettings qs("MusicPlayer", "musicplayer");
    m_lyricLineOffsetSpin->setValue(qs.value("lyrics/lineOffsetMs", 0).toInt());
    m_lyricWordOffsetSpin->setValue(qs.value("lyrics/wordOffsetMs", 0).toInt());

    auto *scrollArea = new QScrollArea;
    scrollArea->setWidget(page);
    scrollArea->setWidgetResizable(true);
    scrollArea->setFrameShape(QFrame::NoFrame);
    scrollArea->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_stack->addWidget(scrollArea);
}

void SettingsWindow::chooseLibraryFolderAndFullRescan()
{
    QString dir = QFileDialog::getExistingDirectory(
        this, "Choose Music Folder",
        QStandardPaths::writableLocation(QStandardPaths::MusicLocation));
    if (dir.isEmpty()) return;
    QSettings s("MusicPlayer", "musicplayer");
    s.setValue("library/folder", dir);
    m_libraryFolderLabel->setText(dir);
    emit hardScanRequested(dir);
}

void SettingsWindow::fullRescanSavedFolder()
{
    QSettings s("MusicPlayer", "musicplayer");
    QString folder = s.value("library/folder", "").toString();
    if (folder.isEmpty()) {
        QMessageBox::warning(this, "No folder set", "Please choose a library folder first.");
        return;
    }
    emit hardScanRequested(folder);
}

void SettingsWindow::softRefreshSavedFolder()
{
    QSettings s("MusicPlayer", "musicplayer");
    QString folder = s.value("library/folder", "").toString();
    if (folder.isEmpty()) {
        QMessageBox::warning(this, "No folder set", "Please choose a library folder first.");
        return;
    }
    emit softScanRequested(folder);
}


// ---------------------------------------------------------------------------
// Spectrum settings helpers
// ---------------------------------------------------------------------------

void SettingsWindow::loadSpectrumSettings()
{
    if (!m_spectrumWidget) return;
    m_spBandCount->setValue(m_spectrumWidget->bandCount());
    m_spBarGapPx->setValue(m_spectrumWidget->barGapPx());
    m_spBarLerpSpeed->setValue(m_spectrumWidget->barLerpSpeed());
    m_spTargetDecayRate->setValue(m_spectrumWidget->targetDecayRate());
    m_spFrameRate->setValue(m_spectrumWidget->frameRate());
    m_spShowPeaks->setChecked(m_spectrumWidget->showPeaks());
    m_spFreqDecayScaleEnabled->setChecked(m_spectrumWidget->freqDecayScaleEnabled());
    m_spFreqDecayScale->setValue(m_spectrumWidget->freqDecayScale());
    m_spPeakDecayRate->setValue(m_spectrumWidget->peakDecayRate());
    m_spPeakDotHeightPx->setValue(m_spectrumWidget->peakDotHeightPx());
    m_spPeakDotOffsetPx->setValue(m_spectrumWidget->peakDotOffsetPx());
    m_spPeakDotMinMag->setValue(m_spectrumWidget->peakDotMinMag());
    m_spGradientMidPoint->setValue(m_spectrumWidget->gradientMidPoint());
    m_spGradientMidLighter->setValue(m_spectrumWidget->gradientMidLighter());
    m_spGradientTopLighter->setValue(m_spectrumWidget->gradientTopLighter());
    m_spAmplitudeScale->setValue(m_spectrumWidget->amplitudeScale());
    m_spFreqAmpScaleEnabled->setChecked(m_spectrumWidget->freqAmpScaleEnabled());
    m_spFreqAmpScale->setValue(m_spectrumWidget->freqAmpScale());
}

void SettingsWindow::applySpectrumSettings()
{
    if (!m_spectrumWidget) return;
    m_spectrumWidget->setBandCount(m_spBandCount->value());
    m_spectrumWidget->setBarGapPx(m_spBarGapPx->value());
    m_spectrumWidget->setBarLerpSpeed(m_spBarLerpSpeed->value());
    m_spectrumWidget->setTargetDecayRate(m_spTargetDecayRate->value());
    m_spectrumWidget->setFrameRate(m_spFrameRate->value());
    m_spectrumWidget->setShowPeaks(m_spShowPeaks->isChecked());
    m_spectrumWidget->setFreqDecayScaleEnabled(m_spFreqDecayScaleEnabled->isChecked());
    m_spectrumWidget->setFreqDecayScale(m_spFreqDecayScale->value());
    m_spectrumWidget->setPeakDecayRate(m_spPeakDecayRate->value());
    m_spectrumWidget->setPeakDotHeightPx(m_spPeakDotHeightPx->value());
    m_spectrumWidget->setPeakDotOffsetPx(m_spPeakDotOffsetPx->value());
    m_spectrumWidget->setPeakDotMinMag(m_spPeakDotMinMag->value());
    m_spectrumWidget->setGradientMidPoint(m_spGradientMidPoint->value());
    m_spectrumWidget->setGradientMidLighter(m_spGradientMidLighter->value());
    m_spectrumWidget->setGradientTopLighter(m_spGradientTopLighter->value());
    m_spectrumWidget->setAmplitudeScale(m_spAmplitudeScale->value());
    m_spectrumWidget->setFreqAmpScaleEnabled(m_spFreqAmpScaleEnabled->isChecked());
    m_spectrumWidget->setFreqAmpScale(m_spFreqAmpScale->value());
    m_spectrumWidget->saveSettings();
}

// ---------------------------------------------------------------------------
// Refresh colour page
// ---------------------------------------------------------------------------

void SettingsWindow::refreshColourPage()
{
    for (int i = 0; i < k_swatchNames.size() && i < m_paletteBoxes.size(); ++i) {
        QColor c = m_currentSwatches.value(k_swatchNames[i]);
        if (c.isValid())
            m_paletteBoxes[i]->setStyleSheet(
                QString("background: %1; border-radius: 4px;").arg(c.name()));
    }
    for (auto &er : m_elementRows) {
        QColor c = m_currentSwatches.value(er.combo->currentText());
        if (c.isValid())
            er.swatchBox->setStyleSheet(
                QString("background: %1; border-radius: 3px;").arg(c.name()));
    }
}

// ---------------------------------------------------------------------------
// Persistence — playlist
// ---------------------------------------------------------------------------

void SettingsWindow::loadSettings()
{
    QSettings s("MusicPlayer", "musicplayer");

    m_columnTable->setRowCount(0);
    int colCount = s.beginReadArray("playlist/columns");
    if (colCount == 0) {
        s.endArray();
        // Same defaults PlaylistWidget seeds a fresh install with — see
        // PlaylistWidget::defaultColumns() for the single source of truth.
        for (const ColumnDef &cd : PlaylistWidget::defaultColumns()) {
            int row = m_columnTable->rowCount();
            m_columnTable->insertRow(row);
            m_columnTable->setCellWidget(row, 0, makeColumnShowCheckbox(cd.enabled));
            m_columnTable->setItem(row, 1, new QTableWidgetItem(cd.name));
            m_columnTable->setItem(row, 2, new QTableWidgetItem(cd.pattern));
            auto *combo = new QComboBox;
            combo->addItems({"Left", "Center", "Right"});
            combo->setCurrentText(cd.alignment == Qt::AlignCenter ? "Center" :
                                      cd.alignment == Qt::AlignRight  ? "Right"  : "Left");
            m_columnTable->setCellWidget(row, 3, combo);
        }
    } else {
        for (int i = 0; i < colCount; ++i) {
            s.setArrayIndex(i);
            int row = m_columnTable->rowCount();
            m_columnTable->insertRow(row);
            m_columnTable->setCellWidget(row, 0, makeColumnShowCheckbox(s.value("enabled", true).toBool()));
            m_columnTable->setItem(row, 1, new QTableWidgetItem(s.value("name").toString()));
            m_columnTable->setItem(row, 2, new QTableWidgetItem(s.value("pattern").toString()));
            auto *combo = new QComboBox;
            combo->addItems({"Left", "Center", "Right"});
            combo->setCurrentText(s.value("alignment", "Left").toString());
            m_columnTable->setCellWidget(row, 3, combo);
        }
        s.endArray();
    }

    m_groupingTable->setRowCount(0);
    int grpCount = s.beginReadArray("playlist/groupings");
    if (grpCount == 0) {
        s.endArray();
        m_groupingTable->insertRow(0);
        m_groupingTable->setItem(0, 0, new QTableWidgetItem("Default"));
        m_groupingTable->setItem(0, 1, new QTableWidgetItem("%album% (%year%)"));
    } else {
        for (int i = 0; i < grpCount; ++i) {
            s.setArrayIndex(i);
            int row = m_groupingTable->rowCount();
            m_groupingTable->insertRow(row);
            m_groupingTable->setItem(row, 0, new QTableWidgetItem(s.value("name").toString()));
            m_groupingTable->setItem(row, 1, new QTableWidgetItem(s.value("pattern").toString()));
        }
        s.endArray();
    }

    // Must match buildCopyMenu()'s fallback in playlistWidget.cpp.
    QString defaultCopyMenuCoreFields =
        "%title%\n"
        "%artist%\n"
        "%album%\n"
        "%albumartist%\n"
        "%track%\n"
        "%disc%\n"
        "%duration%\n"
        "%year%\n"
        "%genre%";
    m_copyMenuCoreFieldsEdit->setPlainText(
        s.value("playlist/copyMenuCoreFields", defaultCopyMenuCoreFields).toString());
    m_copyMenuShowAllTagsCheck->setChecked(
        s.value("playlist/copyMenuShowAllTags", true).toBool());
    m_copyMenuIgnoredTagsEdit->setPlainText(
        s.value("playlist/copyMenuIgnoredTags", "").toString());
    m_copyMenuIgnoredTagsEdit->setEnabled(m_copyMenuShowAllTagsCheck->isChecked());

    m_selectionFollowsPlaybackCheck->setChecked(
        s.value("playlist/selectionFollowsPlayback", true).toBool());

}

void SettingsWindow::saveSettings()
{
    QSettings s("MusicPlayer", "musicplayer");

    s.beginWriteArray("playlist/columns");
    for (int i = 0; i < m_columnTable->rowCount(); ++i) {
        s.setArrayIndex(i);
        auto *showChk = m_columnTable->cellWidget(i, 0)->findChild<QCheckBox*>();
        s.setValue("enabled", showChk && showChk->isChecked());
        s.setValue("name",    m_columnTable->item(i, 1)->text());
        s.setValue("pattern", m_columnTable->item(i, 2)->text());
        auto *combo = qobject_cast<QComboBox*>(m_columnTable->cellWidget(i, 3));
        s.setValue("alignment", combo ? combo->currentText() : "Left");
    }
    s.endArray();

    s.beginWriteArray("playlist/groupings");
    for (int i = 0; i < m_groupingTable->rowCount(); ++i) {
        s.setArrayIndex(i);
        s.setValue("name",    m_groupingTable->item(i, 0)->text());
        s.setValue("pattern", m_groupingTable->item(i, 1)->text());
    }
    s.endArray();

    s.setValue("playlist/copyMenuCoreFields",  m_copyMenuCoreFieldsEdit->toPlainText());
    s.setValue("playlist/copyMenuShowAllTags", m_copyMenuShowAllTagsCheck->isChecked());
    s.setValue("playlist/copyMenuIgnoredTags", m_copyMenuIgnoredTagsEdit->toPlainText());

    s.setValue("playlist/selectionFollowsPlayback", m_selectionFollowsPlaybackCheck->isChecked());
}

// ---------------------------------------------------------------------------
// Persistence — colours
// ---------------------------------------------------------------------------

void SettingsWindow::loadColourSettings()
{
    QHash<QString, QString> map = loadThemeMap();
    for (auto &er : m_elementRows) {
        QString swatch = map.value(er.uiKey, "DarkMuted");
        int idx = k_swatchNames.indexOf(swatch);
        if (idx >= 0)
            er.combo->setCurrentIndex(idx);
    }
}

void SettingsWindow::saveColourSettings()
{
    QSettings s("MusicPlayer", "musicplayer");
    s.beginWriteArray("colours/mappings");
    for (int i = 0; i < m_elementRows.size(); ++i) {
        s.setArrayIndex(i);
        s.setValue("uiKey",      m_elementRows[i].uiKey);
        s.setValue("swatchName", m_elementRows[i].combo->currentText());
    }
    s.endArray();
}
void SettingsWindow::setGstPlayer(GstPlayer *p)
{
    m_gstPlayer = p;
}

void SettingsWindow::setLastfmScrobbler(LastfmScrobbler *l)
{
    m_lastfmScrobbler = l;
    if (!m_lastfmScrobbler) return;

    connect(m_lastfmAuthBtn, &QPushButton::clicked, this, [this]{
        QSettings s("MusicPlayer", "musicplayer");
        s.setValue("lastfm/apiKey", m_lastfmApiKeyEdit->text());
        s.setValue("lastfm/apiSecret", m_lastfmApiSecretEdit->text());

        m_lastfmScrobbler->setCredentials(m_lastfmApiKeyEdit->text(), m_lastfmApiSecretEdit->text());
        m_lastfmScrobbler->requestAuthorization();
        m_lastfmConfirmBtn->setEnabled(true);
    });
    connect(m_lastfmConfirmBtn, &QPushButton::clicked, this, [this]{
        m_lastfmScrobbler->confirmAuthorization();
    });
    connect(m_lastfmSignOutBtn, &QPushButton::clicked, this, [this]{
        m_lastfmScrobbler->signOut();
    });
    connect(m_lastfmScrobbler, &LastfmScrobbler::authenticationSucceeded, this, [this](const QString &user){
        m_lastfmAuthStatusLabel->setText("Connected as " + user);
        m_lastfmConfirmBtn->setEnabled(false);
        m_lastfmSignOutBtn->setEnabled(true);
        m_lastfmKeysContainer->setVisible(false);
    });
    connect(m_lastfmScrobbler, &LastfmScrobbler::authenticationFailed, this, [this](const QString &err){
        QMessageBox::warning(this, "Last.fm authorization failed", err);
    });
    connect(m_lastfmScrobbler, &LastfmScrobbler::signedOut, this, [this]{
        m_lastfmAuthStatusLabel->setText("Not connected");
        m_lastfmSignOutBtn->setEnabled(false);
        m_lastfmConfirmBtn->setEnabled(false);
        m_lastfmKeysContainer->setVisible(true);
    });

    if (m_lastfmScrobbler->isAuthenticated()) {
        m_lastfmAuthStatusLabel->setText("Connected as " + m_lastfmScrobbler->authenticatedUser());
        m_lastfmSignOutBtn->setEnabled(true);
        m_lastfmKeysContainer->setVisible(false);
    }
}

void SettingsWindow::setScanStatus(const QString &msg)
{
    if (m_libraryScanStatusLabel)
        m_libraryScanStatusLabel->setText(msg);
}
void SettingsWindow::setScanProgress(const QString &msg)
{
    if (m_libraryScanStatusLabel)
        m_libraryScanStatusLabel->setText(msg);
}

void SettingsWindow::buildShortcutsPage()
{
    auto *page = new QWidget;
    auto *vbox = new QVBoxLayout(page);
    vbox->setContentsMargins(12, 12, 12, 12);
    vbox->setSpacing(8);

    auto *hint = new QLabel(
        "Click a shortcut cell and press a key combo to rebind. "
        "\"Global\" shortcuts fire even when the player is not focused. "
        "A command can have more than one shortcut — use Add Shortcut below.");
    hint->setWordWrap(true);
    hint->setStyleSheet("color: #888; font-size: 11px;");
    vbox->addWidget(hint);

    auto *addRow = new QHBoxLayout;
    auto *addActionCombo = new QComboBox;
    for (const ShortcutDef &def : GlobalShortcutManager::definitions())
        addActionCombo->addItem(def.displayName, def.id);
    auto *addBtn = new QPushButton("Add Shortcut");
    addRow->addWidget(addActionCombo, 1);
    addRow->addWidget(addBtn);
    vbox->addLayout(addRow);

    m_shortcutTable = new QTableWidget(0, 4);
    m_shortcutTable->setHorizontalHeaderLabels({"Action", "Shortcut", "Global", ""});
    m_shortcutTable->horizontalHeader()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
    m_shortcutTable->horizontalHeader()->setSectionResizeMode(1, QHeaderView::Stretch);
    m_shortcutTable->horizontalHeader()->setSectionResizeMode(2, QHeaderView::ResizeToContents);
    m_shortcutTable->horizontalHeader()->setSectionResizeMode(3, QHeaderView::ResizeToContents);
    m_shortcutTable->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_shortcutTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_shortcutTable->verticalHeader()->setVisible(false);

    for (const ShortcutBinding &b : GlobalShortcutManager::loadBindings())
        addShortcutRow(b.id, b.key, b.global);

    vbox->addWidget(m_shortcutTable, 1);

    connect(addBtn, &QPushButton::clicked, this, [this, addActionCombo]{
        addShortcutRow(addActionCombo->currentData().toString(), QString(), false);
    });

    // ── Restore defaults ────────────────────────────────────────────────────
    // Rebuilds the table from hardcoded defaults in the UI only; nothing is
    // written to disk until the dialog's global Apply/OK is clicked.
    auto *restoreRow = new QHBoxLayout;
    restoreRow->addStretch();
    auto *restoreBtn = new QPushButton("Restore Default Shortcuts");
    restoreRow->addWidget(restoreBtn);
    vbox->addLayout(restoreRow);

    connect(restoreBtn, &QPushButton::clicked, this, [this] {
        m_shortcutTable->setRowCount(0);
        for (const ShortcutDef &def : GlobalShortcutManager::definitions())
            addShortcutRow(def.id, def.defaultKey, def.defaultGlobal);
    });

    m_stack->addWidget(page);
}

void SettingsWindow::addShortcutRow(const QString &actionId, const QString &key, bool global)
{
    QString displayName = actionId;
    for (const ShortcutDef &def : GlobalShortcutManager::definitions())
        if (def.id == actionId) { displayName = def.displayName; break; }

    int row = m_shortcutTable->rowCount();
    m_shortcutTable->insertRow(row);

    auto *nameItem = new QTableWidgetItem(displayName);
    nameItem->setFlags(nameItem->flags() & ~Qt::ItemIsEditable);
    nameItem->setData(Qt::UserRole, actionId);
    m_shortcutTable->setItem(row, 0, nameItem);

    auto *kse = new QKeySequenceEdit(QKeySequence(key));
    m_shortcutTable->setCellWidget(row, 1, kse);

    auto *globalCell = new QWidget;
    auto *gHBox = new QHBoxLayout(globalCell);
    gHBox->setContentsMargins(0, 0, 0, 0);
    gHBox->setAlignment(Qt::AlignCenter);
    auto *chk = new QCheckBox;
    chk->setChecked(global);
    gHBox->addWidget(chk);
    m_shortcutTable->setCellWidget(row, 2, globalCell);

    auto *removeBtn = new QPushButton("✕");
    removeBtn->setFixedWidth(28);
    m_shortcutTable->setCellWidget(row, 3, removeBtn);
    connect(removeBtn, &QPushButton::clicked, this, [this, removeBtn]{
        for (int r = 0; r < m_shortcutTable->rowCount(); ++r) {
            if (m_shortcutTable->cellWidget(r, 3) == removeBtn) {
                m_shortcutTable->removeRow(r);
                break;
            }
        }
    });
}
void SettingsWindow::saveShortcutSettings()
{
    QList<ShortcutBinding> bindings;
    for (int row = 0; row < m_shortcutTable->rowCount(); ++row) {
        ShortcutBinding b;
        b.id = m_shortcutTable->item(row, 0)->data(Qt::UserRole).toString();
        auto *kse = qobject_cast<QKeySequenceEdit *>(m_shortcutTable->cellWidget(row, 1));
        b.key = kse ? kse->keySequence().toString() : QString();
        auto *chk = m_shortcutTable->cellWidget(row, 2)->findChild<QCheckBox *>();
        b.global = chk && chk->isChecked();
        bindings.append(b);
    }
    GlobalShortcutManager::saveBindings(bindings);
}
