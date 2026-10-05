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
    enum ScanMode { SoftScan, HardScan };

    // SoftScan: only add/update changed files.
    // HardScan: caller must clearAll() the DB first; then re-scans everything.
    void scan(const QStringList &directories, ScanMode mode = SoftScan);

    // Shared with the playlist's file drag-in so "what counts as audio" and
    // "where cached art lives" each have exactly one definition.
    static bool isSupportedAudioFile(const QString &path);
    static QString artCachePathFor(const QString &albumArtist, const QString &albumTitle);


    // Cached cover path for this album. If it isn't cached yet, extracts the
    // embedded art from filePath into the cache first. Empty if the file has none.
    static QString ensureArtCached(const QString &filePath, const QString &albumArtist,
                                   const QString &albumTitle);


signals:
    void scanStarted(int totalFiles);
    void fileScanned(const QString &filePath);
    void scanFinished(int tracksAdded, int tracksUpdated);
    void errorOccurred(const QString &message);

private:
    void scanDirectory(const QString &path, QStringList &audioFiles);
    void processFile(const QString &filePath, int &added, int &updated);

    Database *m_db;
    ScanMode        m_scanMode = SoftScan;

    static const QStringList s_audioExtensions;
};
