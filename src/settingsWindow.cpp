#include "settingsWindow.h"
#include <QHBoxLayout>
#include <QVBoxLayout>
#include <QFormLayout>
#include <QDialogButtonBox>
#include <QGroupBox>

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
    auto *page   = new QWidget;
    auto *vbox   = new QVBoxLayout(page);

    // Grouping
    auto *groupBox = new QGroupBox("Grouping");
    auto *gform    = new QFormLayout(groupBox);
    m_groupingFormat = new QLineEdit;
    m_groupingFormat->setPlaceholderText("%album% (%year%)");
    gform->addRow("Format:", m_groupingFormat);
    auto *hint = new QLabel("Available tags: %title% %artist% %album% %year% "
                            "%genre% %track% %disc% %duration% %playcount%");
    hint->setWordWrap(true);
    hint->setStyleSheet("color: #888; font-size: 11px;");
    gform->addRow(hint);
    vbox->addWidget(groupBox);

    // Columns
    auto *colBox  = new QGroupBox("Columns");
    auto *colVbox = new QVBoxLayout(colBox);
    m_colTrackNum = new QCheckBox("#");
    m_colTitle    = new QCheckBox("Title");
    m_colArtist   = new QCheckBox("Artist");
    m_colAlbum    = new QCheckBox("Album");
    m_colDuration = new QCheckBox("Duration");
    colVbox->addWidget(m_colTrackNum);
    colVbox->addWidget(m_colTitle);
    colVbox->addWidget(m_colArtist);
    colVbox->addWidget(m_colAlbum);
    colVbox->addWidget(m_colDuration);
    vbox->addWidget(colBox);

    vbox->addStretch();

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    connect(buttons, &QDialogButtonBox::accepted, this, [this]{
        saveSettings();
        emit playlistSettingsChanged();
        accept();
    });
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    vbox->addWidget(buttons);

    m_stack->addWidget(page);
}

void SettingsWindow::loadSettings()
{
    QSettings s("MusicPlayer", "musicplayer");
    m_groupingFormat->setText(s.value("playlist/groupingFormat", "%album% (%year%)").toString());
    m_colTrackNum->setChecked(s.value("playlist/col_tracknum", true).toBool());
    m_colTitle   ->setChecked(s.value("playlist/col_title",    true).toBool());
    m_colArtist  ->setChecked(s.value("playlist/col_artist",   true).toBool());
    m_colAlbum   ->setChecked(s.value("playlist/col_album",    true).toBool());
    m_colDuration->setChecked(s.value("playlist/col_duration", true).toBool());
}

void SettingsWindow::saveSettings()
{
    QSettings s("MusicPlayer", "musicplayer");
    s.setValue("playlist/groupingFormat", m_groupingFormat->text().isEmpty()
                                              ? "%album% (%year%)" : m_groupingFormat->text());
    s.setValue("playlist/col_tracknum", m_colTrackNum->isChecked());
    s.setValue("playlist/col_title",    m_colTitle->isChecked());
    s.setValue("playlist/col_artist",   m_colArtist->isChecked());
    s.setValue("playlist/col_album",    m_colAlbum->isChecked());
    s.setValue("playlist/col_duration", m_colDuration->isChecked());
}
