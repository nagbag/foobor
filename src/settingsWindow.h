#pragma once
#include <QDialog>
#include <QTreeWidget>
#include <QStackedWidget>
#include <QCheckBox>
#include <QLineEdit>
#include <QLabel>
#include <QPushButton>
#include <QSettings>
#include <QTableWidget>
#include <QComboBox>
#include <QHash>
#include <QColor>
#include <QSlider>
#include <QDoubleSpinBox>
#include <QSpinBox>
#include <QPlainTextEdit>
#include <QListWidget>
#include "globalshortcutmanager.h"
#include "playlistWidget.h"   // ColumnDef, PlaylistWidget::defaultColumns()

class SpectrumWidget;
class GstPlayer;
class LastfmScrobbler;

class SettingsWindow : public QDialog
{
    Q_OBJECT
public:
    enum Page {
        PagePlaylist = 0, PageColours = 1, PageSpectrum = 2, PageLibrary = 3, PageShortcuts = 4,
        PageGeneral = 5, PagePlayback = 6, PageAlbumBrowser = 7, PageArtistList = 8, PageLyricDisplay = 9
    };
    explicit SettingsWindow(QWidget *parent = nullptr);

    void openPage(Page page);
    void openLastPage();
    void updateSwatches(const QHash<QString, QColor> &swatches);
    void setSpectrumWidget(SpectrumWidget *sw);   // call once from MainWindow
    void setGstPlayer(GstPlayer *p);

    void setLastfmScrobbler(LastfmScrobbler *l);

    static QHash<QString, QString> loadThemeMap();

public slots:
    void setScanStatus(const QString &msg);
    void setScanProgress(const QString &msg);

    // Extracted from the Library page's own button handlers so the new
    // File → Library menu (MainWindow) can trigger identical behaviour
    // instead of a second, drifting copy of the same logic.
    void chooseLibraryFolderAndFullRescan();
    void fullRescanSavedFolder();
    void softRefreshSavedFolder();

signals:
    void playlistSettingsChanged();
    void colourSettingsChanged();
    void hardScanRequested(const QString &folder);
    void softScanRequested(const QString &folder);
    void shortcutsChanged();
    void volumeSettingsChanged();
    void performanceSettingsChanged();

    void statusBarSettingsChanged();

    void replayGainSettingsChanged();

    void variantGroupingSettingsChanged();

    void artistListSettingsChanged();
    void lyricSettingsChanged();


private:

    void saveAllSettings();   // called by the global Apply/OK bar; saves every page's pending changes
    void refreshPerformanceCheckboxes();   // called from openPage(); keeps the two animation
        // checkboxes correct if the View menu changed them
        // since this dialog was last shown
    void buildPlaylistPage();
    QWidget *makeColumnShowCheckbox(bool checked);   // centered checkbox for the column table's "Show" cell
    void buildColoursPage();
    void buildSpectrumPage();
    void refreshColourPage();

    void loadSettings();
    void saveSettings();
    void loadColourSettings();
    void saveColourSettings();
    void loadSpectrumSettings();
    void applySpectrumSettings();   // pushes UI values → SpectrumWidget + saves

    void buildLibraryPage();
    void buildGeneralPage();
    void buildPlaybackPage();
    void buildAlbumBrowserPage();
    void buildArtistListPage();
    void buildLyricDisplayPage();
    void reconcileVariantPriorityList();   // keeps the priority list in sync with the suffix textbox

    void buildShortcutsPage();
    void addShortcutRow(const QString &actionId, const QString &key, bool global);
    void saveShortcutSettings();

    // Shortcuts page
    QTableWidget *m_shortcutTable = nullptr;

    QCheckBox *m_bgAnimationsCheck = nullptr;
    QCheckBox *m_spectrumAnimationsCheck = nullptr;

    // Library page
    QLabel      *m_libraryFolderLabel = nullptr;
    QLineEdit   *m_multiArtistSeparatorEdit = nullptr;   // Settings → Library → Multi-artist tagging

    QTreeWidget    *m_categoryList;
    QStackedWidget *m_stack;

    // Playlist page
    QTableWidget *m_columnTable;
    QTableWidget *m_groupingTable;
    QLineEdit    *m_groupingFormat = nullptr;

    QPlainTextEdit *m_copyMenuCoreFieldsEdit   = nullptr;
    QCheckBox      *m_copyMenuShowAllTagsCheck = nullptr;
    QPlainTextEdit *m_copyMenuIgnoredTagsEdit  = nullptr;

    QCheckBox      *m_selectionFollowsPlaybackCheck = nullptr;

    // Colours page
    struct ElementRow {
        QString    uiKey;
        QLabel    *swatchBox;
        QComboBox *combo;
    };
    QList<ElementRow>      m_elementRows;
    QList<QLabel*>         m_paletteBoxes;
    QHash<QString, QColor> m_currentSwatches;

    // Spectrum page controls
    QSpinBox       *m_spBandCount          = nullptr;
    QSpinBox       *m_spBarGapPx           = nullptr;
    QSpinBox       *m_spPeakDotHeightPx    = nullptr;
    QDoubleSpinBox *m_spPeakDotMinMag      = nullptr;
    QDoubleSpinBox *m_spPeakDotOffsetPx    = nullptr;
    QDoubleSpinBox *m_spBarLerpSpeed       = nullptr;
    QDoubleSpinBox *m_spTargetDecayRate    = nullptr;
    QDoubleSpinBox *m_spPeakDecayRate      = nullptr;
    QDoubleSpinBox *m_spGradientMidPoint   = nullptr;
    QSpinBox       *m_spGradientMidLighter = nullptr;
    QSpinBox       *m_spGradientTopLighter = nullptr;
    QSpinBox       *m_spFrameRate          = nullptr;
    QCheckBox      *m_spShowPeaks          = nullptr;
    QCheckBox      *m_spFreqDecayScaleEnabled = nullptr;
    QDoubleSpinBox *m_spFreqDecayScale        = nullptr;
    QCheckBox      *m_spFreqAmpScaleEnabled = nullptr;
    QDoubleSpinBox *m_spFreqAmpScale        = nullptr;

    SpectrumWidget *m_spectrumWidget = nullptr;
    QDoubleSpinBox *m_spAmplitudeScale = nullptr;
    GstPlayer      *m_gstPlayer      = nullptr;

    LastfmScrobbler *m_lastfmScrobbler = nullptr;
    QLabel      *m_lastfmAuthStatusLabel     = nullptr;
    QPushButton *m_lastfmAuthBtn             = nullptr;
    QPushButton *m_lastfmConfirmBtn          = nullptr;
    QPushButton *m_lastfmSignOutBtn          = nullptr;
    QWidget *m_lastfmKeysContainer           = nullptr;
    QCheckBox   *m_lastfmEnabledCheck        = nullptr;
    QCheckBox   *m_lastfmNowPlayingCheck     = nullptr;
    QLineEdit   *m_lastfmArtistFormat        = nullptr;
    QLineEdit   *m_lastfmAlbumArtistFormat   = nullptr;
    QLineEdit   *m_lastfmAlbumFormat         = nullptr;
    QLineEdit   *m_lastfmTitleFormat         = nullptr;
    QLineEdit   *m_lastfmMbidFormat          = nullptr;
    QLineEdit   *m_lastfmSkipFormat          = nullptr;
    QLineEdit *m_lastfmApiKeyEdit    = nullptr;
    QLineEdit *m_lastfmApiSecretEdit = nullptr;

    QLabel *m_libraryScanStatusLabel = nullptr;

    static const QStringList k_swatchNames;
    QPlainTextEdit *m_suffixEdit = nullptr;

    QCheckBox      *m_groupVariantsCheck  = nullptr;
    QComboBox      *m_variantPrimaryCombo = nullptr;
    QListWidget    *m_variantDefaultPriorityList = nullptr;
    QPushButton    *m_variantPriorityUpBtn   = nullptr;
    QPushButton    *m_variantPriorityDownBtn = nullptr;

    QDoubleSpinBox *m_volMin = nullptr;
    QDoubleSpinBox *m_volMax = nullptr;
    QDoubleSpinBox *m_volStep = nullptr;

    QCheckBox *m_bgStopMinimizedCheck = nullptr;
    QCheckBox *m_bgStopNotExposedCheck = nullptr;
    QCheckBox *m_spectrumStopMinimizedCheck = nullptr;
    QCheckBox *m_spectrumStopNotExposedCheck = nullptr;

    QCheckBox *m_showStatusBarCheck = nullptr;

    QComboBox *m_browserEnterActionCombo = nullptr;

    QCheckBox *m_singleClickLoadsPlaylistCheck = nullptr;
    QComboBox *m_multiAlbumOrderCombo          = nullptr;

    QCheckBox *m_artistStripTheCheck = nullptr;
    QCheckBox *m_artistStripACheck   = nullptr;

    QSpinBox *m_lyricLineOffsetSpin = nullptr;
    QSpinBox *m_lyricWordOffsetSpin = nullptr;

    QComboBox *m_rgModeCombo         = nullptr;
    QSlider   *m_rgPreampWithRG      = nullptr;
    QLabel    *m_rgPreampWithRGLabel = nullptr;
    QSlider   *m_rgPreampWithoutRG      = nullptr;
    QLabel    *m_rgPreampWithoutRGLabel = nullptr;
};
