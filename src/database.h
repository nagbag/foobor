#pragma once

#include <QString>
#include <QSqlDatabase>
#include <QList>

struct Artist {
    int id = -1;
    QString name;
    QString sortName;
};

struct Album {
    int id = -1;
    int artistId = -1;
    QString title;
    int year = 0;
    QString genre;
    QString artPath;
};

struct Track {
    int id = -1;
    int albumId = -1;
    int artistId = -1;
    QString title;
    int trackNumber = 0;
    int discNumber = 1;
    int durationMs = 0;
    QString filePath;
    qint64 fileMtime = 0;
    int playCount = 0;
};

class Database
{
public:
    Database();
    ~Database();

    bool open(const QString &path);
    void close();

    // Upsert operations (insert or update)
    int upsertArtist(const QString &name);
    int upsertAlbum(int artistId, const QString &title, int year,
                    const QString &genre, const QString &artPath);
    void upsertTrack(const Track &track);

    // Check if a file needs re-scanning (mtime changed)
    bool trackNeedsUpdate(const QString &filePath, qint64 mtime);

    void clearAll();

    // album creation date
    void updateAlbumFolderCreationDate(int albumId);
    void backfillAlbumFolderCreationDates();
    void refreshAllAlbumFolderDates();

    // Fetch data for UI
    QList<Artist> allArtists();
    QList<Album>  albumsByArtist(int artistId);
    Album albumById(int albumId);
    QList<Track>  tracksByAlbum(int albumId);
    QList<Track>  allTracks();
    Artist artistById(int id);

private:
    void createTables();
    QSqlDatabase m_db;
};
