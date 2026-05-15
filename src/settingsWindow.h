#pragma once
#include <QDialog>
#include <QListWidget>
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

class SettingsWindow : public QDialog
{
    Q_OBJECT
public:
    enum Page { PagePlaylist = 0, PageColours = 1 };

    explicit SettingsWindow(QWidget *parent = nullptr);

    // Open directly to a specific page (e.g. from playlist right-click)
    void openPage(Page page);

    // Feed the current album swatches in so the colour page shows live previews.
    void updateSwatches(const QHash<QString, QColor> &swatches);

    // Read the saved UI-key -> swatch-name mappings (used by MainWindow)
    static QHash<QString, QString> loadThemeMap();

signals:
    void playlistSettingsChanged();
    void colourSettingsChanged();

private:
    void buildPlaylistPage();
    void buildColoursPage();
    void refreshColourPage();       // repaint swatch previews + selection combos

    void loadSettings();
    void saveSettings();
    void loadColourSettings();
    void saveColourSettings();

    QListWidget    *m_categoryList;
    QStackedWidget *m_stack;

    // Playlist page
    QTableWidget *m_columnTable;
    QTableWidget *m_groupingTable;
    QLineEdit    *m_groupingFormat = nullptr;

    // Colours page
    struct ElementRow {
        QString    uiKey;
        QLabel    *swatchBox;   // shows the currently-mapped colour
        QComboBox *combo;
    };
    QList<ElementRow>        m_elementRows;
    QList<QLabel*>           m_paletteBoxes; // the 6 raw swatch squares at top

    QHash<QString, QColor>   m_currentSwatches;

    static const QStringList k_swatchNames;
};
