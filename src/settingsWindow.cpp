#include "settingsWindow.h"
#include <QHBoxLayout>
#include <QVBoxLayout>
#include <QFormLayout>
#include <QDialogButtonBox>
#include <QGroupBox>

#include <QComboBox>
#include <QHeaderView>

SettingsWindow::SettingsWindow(QWidget *parent)
    : QDialog(parent)
{
    setWindowTitle("Settings");
    setMinimumSize(600, 400);

    auto *root = new QHBoxLayout(this);

    m_categoryList = new QListWidget(this);
    m_categoryList->setFixedWidth(140);
    m_categoryList->addItem("Playlist");
    root->addWidget(m_categoryList);

    m_stack = new QStackedWidget(this);
    root->addWidget(m_stack, 1);

    buildPlaylistPage();

    connect(m_categoryList, &QListWidget::currentRowChanged,
            m_stack, &QStackedWidget::setCurrentIndex);
    m_categoryList->setCurrentRow(0);

    loadSettings();
}

void SettingsWindow::buildPlaylistPage()
{
    auto *page = new QWidget;
    auto *vbox = new QVBoxLayout(page);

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

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Apply | QDialogButtonBox::Cancel);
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
        const auto selected = m_columnTable->selectedItems();
        if (!selected.isEmpty())
            m_columnTable->removeRow(m_columnTable->currentRow());
    });

    connect(addGrp, &QPushButton::clicked, this, [this]{
        int row = m_groupingTable->rowCount();
        m_groupingTable->insertRow(row);
        m_groupingTable->setItem(row, 0, new QTableWidgetItem("New Grouping"));
        m_groupingTable->setItem(row, 1, new QTableWidgetItem("%album% (%year%)"));
    });

    connect(removeGrp, &QPushButton::clicked, this, [this]{
        const auto selected = m_groupingTable->selectedItems();
        if (!selected.isEmpty())
            m_groupingTable->removeRow(m_groupingTable->currentRow());
    });

    m_stack->addWidget(page);
}
void SettingsWindow::loadSettings()
{
    QSettings s("MusicPlayer", "musicplayer");

    // Columns
    m_columnTable->setRowCount(0);
    int colCount = s.beginReadArray("playlist/columns");
    if (colCount == 0) {
        s.endArray();
        // Defaults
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

    // Groupings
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
        s.setValue("name",      m_columnTable->item(i, 0)->text());
        s.setValue("pattern",   m_columnTable->item(i, 1)->text());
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
