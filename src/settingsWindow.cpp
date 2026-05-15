#include "settingsWindow.h"
#include <QHBoxLayout>
#include <QVBoxLayout>
#include <QFormLayout>
#include <QDialogButtonBox>
#include <QGroupBox>
#include <QHeaderView>
#include <QScrollArea>

// ---------------------------------------------------------------------------
// Static data
// ---------------------------------------------------------------------------

const QStringList SettingsWindow::k_swatchNames = {
    "Vibrant", "LightVibrant", "DarkVibrant",
    "Muted",   "LightMuted",   "DarkMuted"
};

// Default mappings (mirrors the old theme.json defaults)
static const QList<QPair<QString,QString>> k_defaultMappings = {
    { "elements",  "LightMuted"  },
    { "transport", "DarkMuted"   },
    { "seekbar",   "DarkVibrant" },
    { "buttons",   "Vibrant"     },
    { "spectrum",  "Vibrant"     },
    };

static const QList<QPair<QString,QString>> k_elementLabels = {
    { "elements",  "Text / labels"    },
    { "transport", "Transport bar"    },
    { "seekbar",   "Seek / volume bar"},
    { "buttons",   "Play button"      },
    { "spectrum",  "Spectrum bars"    },
    };

// ---------------------------------------------------------------------------
// Constructor
// ---------------------------------------------------------------------------

SettingsWindow::SettingsWindow(QWidget *parent)
    : QDialog(parent)
{
    setWindowTitle("Settings");
    setMinimumSize(680, 520);

    auto *root = new QHBoxLayout(this);
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(0);

    m_categoryList = new QListWidget(this);
    m_categoryList->setFixedWidth(150);
    m_categoryList->setFrameShape(QFrame::NoFrame);
    m_categoryList->addItem("Playlist");
    m_categoryList->addItem("Colours");
    root->addWidget(m_categoryList);

    // Thin separator line
    auto *sep = new QFrame(this);
    sep->setFrameShape(QFrame::VLine);
    sep->setFrameShadow(QFrame::Sunken);
    root->addWidget(sep);

    m_stack = new QStackedWidget(this);
    root->addWidget(m_stack, 1);

    buildPlaylistPage();   // index 0
    buildColoursPage();    // index 1

    connect(m_categoryList, &QListWidget::currentRowChanged,
            m_stack, &QStackedWidget::setCurrentIndex);
    m_categoryList->setCurrentRow(0);

    loadSettings();
    loadColourSettings();
}

// ---------------------------------------------------------------------------
// Public API
// ---------------------------------------------------------------------------

void SettingsWindow::openPage(Page page)
{
    m_categoryList->setCurrentRow(static_cast<int>(page));
    show();
    raise();
    activateWindow();
}

void SettingsWindow::updateSwatches(const QHash<QString, QColor> &swatches)
{
    m_currentSwatches = swatches;
    refreshColourPage();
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

    // ── Custom columns ───────────────────────────────────────────────────────
    auto *colGroup = new QGroupBox("Custom columns");
    auto *colVbox  = new QVBoxLayout(colGroup);

    m_columnTable = new QTableWidget(0, 3);
    m_columnTable->setHorizontalHeaderLabels({"Name", "Pattern", "Alignment"});
    m_columnTable->horizontalHeader()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
    m_columnTable->horizontalHeader()->setSectionResizeMode(1, QHeaderView::Stretch);
    m_columnTable->horizontalHeader()->setSectionResizeMode(2, QHeaderView::ResizeToContents);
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
        "%track% %disc% %duration% %playcount% — plus any tag your files contain e.g. %composer%");
    hint->setWordWrap(true);
    hint->setStyleSheet("color: #888; font-size: 11px;");
    colVbox->addWidget(hint);
    vbox->addWidget(colGroup);

    // ── Custom grouping schemes ──────────────────────────────────────────────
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
    vbox->addWidget(grpGroup);

    vbox->addStretch();

    auto *buttons = new QDialogButtonBox(
        QDialogButtonBox::Ok | QDialogButtonBox::Apply | QDialogButtonBox::Cancel);
    connect(buttons, &QDialogButtonBox::accepted, this, [this]{
        saveSettings();
        emit playlistSettingsChanged();
        accept();
    });
    connect(buttons->button(QDialogButtonBox::Apply), &QPushButton::clicked, this, [this]{
        saveSettings();
        emit playlistSettingsChanged();
    });
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    vbox->addWidget(buttons);

    // ── Add/remove connections ───────────────────────────────────────────────
    connect(addCol, &QPushButton::clicked, this, [this]{
        int row = m_columnTable->rowCount();
        m_columnTable->insertRow(row);
        m_columnTable->setItem(row, 0, new QTableWidgetItem("New Column"));
        m_columnTable->setItem(row, 1, new QTableWidgetItem("%title%"));
        auto *alignCombo = new QComboBox;
        alignCombo->addItems({"Left", "Center", "Right"});
        m_columnTable->setCellWidget(row, 2, alignCombo);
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

    m_stack->addWidget(page);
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

    // ── Live palette swatches ────────────────────────────────────────────────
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

    // ── Element → swatch mappings ────────────────────────────────────────────
    auto *mapGroup = new QGroupBox("UI element colour mapping");
    auto *form     = new QFormLayout(mapGroup);
    form->setSpacing(10);

    for (const auto &kv : k_elementLabels) {
        auto *row = new QHBoxLayout;
        row->setSpacing(8);

        // Small coloured square showing the currently-mapped swatch colour
        auto *swatchBox = new QLabel;
        swatchBox->setFixedSize(24, 24);
        swatchBox->setStyleSheet("background: #333; border-radius: 3px;");

        auto *combo = new QComboBox;
        combo->addItems(k_swatchNames);

        // When combo changes, repaint the swatch box immediately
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
        er.uiKey    = kv.first;
        er.swatchBox = swatchBox;
        er.combo     = combo;
        m_elementRows.append(er);
    }
    vbox->addWidget(mapGroup);
    vbox->addStretch();

    // ── Buttons ──────────────────────────────────────────────────────────────
    auto *buttons = new QDialogButtonBox(
        QDialogButtonBox::Ok | QDialogButtonBox::Apply | QDialogButtonBox::Cancel);
    connect(buttons, &QDialogButtonBox::accepted, this, [this]{
        saveColourSettings();
        emit colourSettingsChanged();
        accept();
    });
    connect(buttons->button(QDialogButtonBox::Apply), &QPushButton::clicked, this, [this]{
        saveColourSettings();
        emit colourSettingsChanged();
    });
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    vbox->addWidget(buttons);

    m_stack->addWidget(page);
}

// ---------------------------------------------------------------------------
// Refresh colour page with latest swatches
// ---------------------------------------------------------------------------

void SettingsWindow::refreshColourPage()
{
    // Update the raw palette preview boxes
    for (int i = 0; i < k_swatchNames.size() && i < m_paletteBoxes.size(); ++i) {
        QColor c = m_currentSwatches.value(k_swatchNames[i]);
        if (c.isValid())
            m_paletteBoxes[i]->setStyleSheet(
                QString("background: %1; border-radius: 4px;").arg(c.name()));
    }

    // Update the per-element swatch boxes to match the selected combo value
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
        auto addDefault = [this](const QString &name, const QString &pattern, const QString &align){
            int row = m_columnTable->rowCount();
            m_columnTable->insertRow(row);
            m_columnTable->setItem(row, 0, new QTableWidgetItem(name));
            m_columnTable->setItem(row, 1, new QTableWidgetItem(pattern));
            auto *combo = new QComboBox;
            combo->addItems({"Left", "Center", "Right"});
            combo->setCurrentText(align);
            m_columnTable->setCellWidget(row, 2, combo);
        };
        addDefault("#",        "%track%",    "Center");
        addDefault("Title",    "%title%",    "Left");
        addDefault("Artist",   "%artist%",   "Left");
        addDefault("Album",    "%album%",    "Left");
        addDefault("Duration", "%duration%", "Left");
    } else {
        for (int i = 0; i < colCount; ++i) {
            s.setArrayIndex(i);
            int row = m_columnTable->rowCount();
            m_columnTable->insertRow(row);
            m_columnTable->setItem(row, 0, new QTableWidgetItem(s.value("name").toString()));
            m_columnTable->setItem(row, 1, new QTableWidgetItem(s.value("pattern").toString()));
            auto *combo = new QComboBox;
            combo->addItems({"Left", "Center", "Right"});
            combo->setCurrentText(s.value("alignment", "Left").toString());
            m_columnTable->setCellWidget(row, 2, combo);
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
}

void SettingsWindow::saveSettings()
{
    QSettings s("MusicPlayer", "musicplayer");

    s.beginWriteArray("playlist/columns");
    for (int i = 0; i < m_columnTable->rowCount(); ++i) {
        s.setArrayIndex(i);
        s.setValue("name",    m_columnTable->item(i, 0)->text());
        s.setValue("pattern", m_columnTable->item(i, 1)->text());
        auto *combo = qobject_cast<QComboBox*>(m_columnTable->cellWidget(i, 2));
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
