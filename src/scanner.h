#pragma once

#include "database.h"
#include <QObject>
#include <QStringList>

// Scanner runs on a background thread and emits progress signals
// so the UI stays responsive during a large library scan.
class Scanner : public QObject
{
    Q_OBJECT

public:
    explicit Scanner(Database *db, QObject *parent = nullptr);

    // Call this to start a scan of the given root directories
    void scan(const QStringList &directories);

signals:
    void scanStarted(int totalFiles);
    void fileScanned(const QString &filePath);
    void scanFinished(int tracksAdded, int tracksUpdated);
    void errorOccurred(const QString &message);

private:
    void scanDirectory(const QString &path, QStringList &audioFiles);
    void processFile(const QString &filePath, int &added, int &updated);

    Database *m_db;

    static const QStringList s_audioExtensions;
};
