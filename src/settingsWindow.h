#pragma once
#include <QDialog>
#include <QListWidget>
#include <QStackedWidget>
#include <QCheckBox>
#include <QLineEdit>
#include <QLabel>
#include <QPushButton>
#include <QSettings>

class SettingsWindow : public QDialog
{
    Q_OBJECT
public:
    explicit SettingsWindow(QWidget *parent = nullptr);

signals:
    void playlistSettingsChanged();

private:
    void buildPlaylistPage();
    void loadSettings();
    void saveSettings();

    QListWidget    *m_categoryList;
    QStackedWidget *m_stack;

    // Playlist page widgets
    QLineEdit *m_groupingFormat;
    QCheckBox *m_colTrackNum;
    QCheckBox *m_colTitle;
    QCheckBox *m_colArtist;
    QCheckBox *m_colAlbum;
    QCheckBox *m_colDuration;
};
