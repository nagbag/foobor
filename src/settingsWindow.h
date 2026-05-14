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
    QTableWidget *m_columnTable;
    QTableWidget *m_groupingTable;
};
