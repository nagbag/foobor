#include "database.h"

#include <QSqlQuery>
#include <QSqlError>
#include <QDebug>
#include <QVariant>
#include <QFileInfo>
#include <QDir>
#include <QDateTime>
#include <sys/stat.h>
#include <ctime>
#include <cerrno>

Database::Database() {}
Database::~Database() { close(); }

bool Database::open(const QString &path)
{
    m_db = QSqlDatabase::addDatabase("QSQLITE");
    m_db.setDatabaseName(path);

    if (!m_db.open()) {
        qWarning() << "Failed to open database:" << m_db.lastError().text();
        return false;
    }

    QSqlQuery q(m_db);
    q.exec("PRAGMA journal_mode=WAL");
    q.exec("PRAGMA foreign_keys=ON");

    createTables();               // this now also adds folder_creation_date column
    refreshAllAlbumFolderDates();

    return true;
}

void Database::close()
{
    if (m_db.isOpen())
        m_db.close();
}
void Database::clearAll()
{
    QSqlQuery q(m_db);
    q.exec("DELETE FROM playlist_tracks");
    q.exec("DELETE FROM playlists");
    q.exec("DELETE FROM tracks");
    q.exec("DELETE FROM albums");
    q.exec("DELETE FROM artists");
    // Reset autoincrement counters
    q.exec("DELETE FROM sqlite_sequence WHERE name IN "
           "('artists','albums','tracks','playlists','playlist_tracks')");
}
void Database::createTables()
{
    QSqlQuery q(m_db);

    q.exec(R"(
        CREATE TABLE IF NOT EXISTS artists (
            id        INTEGER PRIMARY KEY AUTOINCREMENT,
            name      TEXT NOT NULL,
            sort_name TEXT NOT NULL,
            art_path  TEXT
        )
    )");

    q.exec(R"(
        CREATE TABLE IF NOT EXISTS albums (
            id        INTEGER PRIMARY KEY AUTOINCREMENT,
            artist_id INTEGER REFERENCES artists(id),
            title     TEXT NOT NULL,
            year      INTEGER,
            genre     TEXT,
            art_path  TEXT
        )
    )");

    q.exec(R"(
        CREATE TABLE IF NOT EXISTS tracks (
            id           INTEGER PRIMARY KEY AUTOINCREMENT,
            album_id     INTEGER REFERENCES albums(id),
            artist_id    INTEGER REFERENCES artists(id),
            title        TEXT NOT NULL,
            track_number INTEGER,
            disc_number  INTEGER DEFAULT 1,
            duration_ms  INTEGER,
            file_path    TEXT NOT NULL UNIQUE,
            file_mtime   INTEGER,
            play_count   INTEGER DEFAULT 0,
            last_played  INTEGER,
            date_added   INTEGER DEFAULT (strftime('%s','now'))
        )
    )");

    q.exec(R"(
        CREATE TABLE IF NOT EXISTS playlists (
            id         INTEGER PRIMARY KEY AUTOINCREMENT,
            name       TEXT NOT NULL,
            created_at INTEGER DEFAULT (strftime('%s','now'))
        )
    )");

    q.exec(R"(
        CREATE TABLE IF NOT EXISTS playlist_tracks (
            playlist_id INTEGER REFERENCES playlists(id) ON DELETE CASCADE,
            track_id    INTEGER REFERENCES tracks(id)    ON DELETE CASCADE,
            position    INTEGER NOT NULL,
            PRIMARY KEY (playlist_id, track_id)
        )
    )");

    QSqlQuery pragma(m_db);
    pragma.exec("PRAGMA table_info(albums)");
    bool hasFolderDate = false;
    while (pragma.next()) {
        if (pragma.value(1).toString() == "folder_creation_date") {
            hasFolderDate = true;
            break;
        }
    }
    if (!hasFolderDate) {
        QSqlQuery alter(m_db);
        alter.exec("ALTER TABLE albums ADD COLUMN folder_creation_date INTEGER");
        if (alter.lastError().isValid())
            qWarning() << "Failed to add folder_creation_date:" << alter.lastError().text();
    }


    // Indexes for common queries
    q.exec("CREATE INDEX IF NOT EXISTS idx_tracks_album  ON tracks(album_id)");
    q.exec("CREATE INDEX IF NOT EXISTS idx_tracks_artist ON tracks(artist_id)");
    q.exec("CREATE INDEX IF NOT EXISTS idx_albums_artist ON albums(artist_id)");
}

int Database::upsertArtist(const QString &name)
{
    // Return existing artist id if found
    QSqlQuery find(m_db);
    find.prepare("SELECT id FROM artists WHERE name = ?");
    find.addBindValue(name);
    find.exec();
    if (find.next())
        return find.value(0).toInt();

    // Insert new artist
    // sort_name: move leading "The " to end e.g. "The Beatles" -> "Beatles, The"
    QString sortName = name;
    if (sortName.startsWith("The ", Qt::CaseInsensitive))
        sortName = sortName.mid(4) + ", The";

    QSqlQuery ins(m_db);
    ins.prepare("INSERT INTO artists (name, sort_name) VALUES (?, ?)");
    ins.addBindValue(name);
    ins.addBindValue(sortName);
    ins.exec();
    return ins.lastInsertId().toInt();
}

int Database::upsertAlbum(int artistId, const QString &title, int year,
                           const QString &genre, const QString &artPath)
{
    QSqlQuery find(m_db);
    find.prepare("SELECT id FROM albums WHERE artist_id = ? AND title = ?");
    find.addBindValue(artistId);
    find.addBindValue(title);
    find.exec();
    if (find.next())
        return find.value(0).toInt();

    QSqlQuery ins(m_db);
    ins.prepare("INSERT INTO albums (artist_id, title, year, genre, art_path) "
                "VALUES (?, ?, ?, ?, ?)");
    ins.addBindValue(artistId);
    ins.addBindValue(title);
    ins.addBindValue(year);
    ins.addBindValue(genre);
    ins.addBindValue(artPath);
    ins.exec();
    return ins.lastInsertId().toInt();
}

void Database::upsertTrack(const Track &t)
{
    QSqlQuery q(m_db);
    q.prepare(R"(
        INSERT INTO tracks
            (album_id, artist_id, title, track_number, disc_number,
             duration_ms, file_path, file_mtime)
        VALUES (?, ?, ?, ?, ?, ?, ?, ?)
        ON CONFLICT(file_path) DO UPDATE SET
            album_id     = excluded.album_id,
            artist_id    = excluded.artist_id,
            title        = excluded.title,
            track_number = excluded.track_number,
            disc_number  = excluded.disc_number,
            duration_ms  = excluded.duration_ms,
            file_mtime   = excluded.file_mtime
    )");
    q.addBindValue(t.albumId);
    q.addBindValue(t.artistId);
    q.addBindValue(t.title);
    q.addBindValue(t.trackNumber);
    q.addBindValue(t.discNumber);
    q.addBindValue(t.durationMs);
    q.addBindValue(t.filePath);
    q.addBindValue(t.fileMtime);
    q.exec();

    if (q.lastError().isValid())
        qWarning() << "upsertTrack error:" << q.lastError().text();

    QSqlQuery check(m_db);
    check.prepare("SELECT folder_creation_date FROM albums WHERE id = ?");
    check.addBindValue(t.albumId);
    check.exec();
    if (check.next() && check.value(0).isNull()) {
        updateAlbumFolderCreationDate(t.albumId);
    }

}

bool Database::trackNeedsUpdate(const QString &filePath, qint64 mtime)
{
    QSqlQuery q(m_db);
    q.prepare("SELECT file_mtime FROM tracks WHERE file_path = ?");
    q.addBindValue(filePath);
    q.exec();
    if (!q.next())
        return true; // Not in DB yet
    return q.value(0).toLongLong() != mtime;
}

QList<Artist> Database::allArtists()
{

    QList<Artist> list;

    // Custom new albums
    Artist newArtistsAlbums;
    newArtistsAlbums.id = -2;
    newArtistsAlbums.name = "New Albums";
    newArtistsAlbums.sortName = "";
    list.append(newArtistsAlbums);

    // Custom allartists
    Artist allArtists;
    allArtists.id = -1;
    allArtists.name = "All Artists";
    allArtists.sortName = "";
    list.append(allArtists);


    QSqlQuery q("SELECT id, name, sort_name FROM artists ORDER BY sort_name", m_db);
    while (q.next()) {
        Artist a;
        a.id       = q.value(0).toInt();
        a.name     = q.value(1).toString();
        a.sortName = q.value(2).toString();
        list.append(a);
    }
    return list;
}

QList<Album> Database::albumsByArtist(int artistId)
{
    QList<Album> list;
    QSqlQuery q(m_db);

    qDebug() << "albumsByArtist:" << artistId;
    if (artistId == -1){ // all artists
        q.prepare("SELECT id, artist_id, title, year, genre, art_path "
                  "FROM albums ORDER BY year DESC, title");
    }
    else if (artistId == -2) { // new albums (most recent folder creation first)
        q.prepare("SELECT id, artist_id, title, year, genre, art_path "
                  "FROM albums ORDER BY folder_creation_date DESC NULLS LAST, title");
    }
    else {
        q.prepare("SELECT id, artist_id, title, year, genre, art_path "
                  "FROM albums WHERE artist_id = ? ORDER BY year DESC, title");
        q.addBindValue(artistId);
    }
    q.exec();
    while (q.next()) {
        Album a;
        a.id       = q.value(0).toInt();
        a.artistId = q.value(1).toInt();   // always from DB
        a.title    = q.value(2).toString();
        a.year     = q.value(3).toInt();
        a.genre    = q.value(4).toString();
        a.artPath  = q.value(5).toString();
        list.append(a);
        //qDebug() << a.title;
    }
    qDebug() << "albumsByArtist(-2) returning" << list.size() << "albums";
    return list;
}

QList<Track> Database::tracksByAlbum(int albumId)
{
    QList<Track> list;
    QSqlQuery q(m_db);
    q.prepare("SELECT id, artist_id, title, track_number, disc_number, "
              "duration_ms, file_path, play_count FROM tracks "
              "WHERE album_id = ? ORDER BY disc_number, track_number");
    q.addBindValue(albumId);
    q.exec();
    while (q.next()) {
        Track t;
        t.id          = q.value(0).toInt();
        t.albumId     = albumId;
        t.artistId    = q.value(1).toInt();
        t.title       = q.value(2).toString();
        t.trackNumber = q.value(3).toInt();
        t.discNumber  = q.value(4).toInt();
        t.durationMs  = q.value(5).toInt();
        t.filePath    = q.value(6).toString();
        t.playCount   = q.value(7).toInt();
        list.append(t);
    }
    return list;
}

QList<Track> Database::allTracks()
{
    QList<Track> list;
    QSqlQuery q("SELECT id, album_id, artist_id, title, track_number, "
                "disc_number, duration_ms, file_path, play_count "
                "FROM tracks ORDER BY title", m_db);
    while (q.next()) {
        Track t;
        t.id          = q.value(0).toInt();
        t.albumId     = q.value(1).toInt();
        t.artistId    = q.value(2).toInt();
        t.title       = q.value(3).toString();
        t.trackNumber = q.value(4).toInt();
        t.discNumber  = q.value(5).toInt();
        t.durationMs  = q.value(6).toInt();
        t.filePath    = q.value(7).toString();
        t.playCount   = q.value(8).toInt();
        list.append(t);
    }
    return list;
}
Album Database::albumById(int albumId)
{
    Album a;
    QSqlQuery q(m_db);
    q.prepare("SELECT id, artist_id, title, year, genre, art_path FROM albums WHERE id = ?");
    q.addBindValue(albumId);
    q.exec();
    if (q.next()) {
        a.id       = q.value(0).toInt();
        a.artistId = q.value(1).toInt();
        a.title    = q.value(2).toString();
        a.year     = q.value(3).toInt();
        a.genre    = q.value(4).toString();
        a.artPath  = q.value(5).toString();
    }
    return a;
}
Artist Database::artistById(int id)
{
    Artist a;
    QSqlQuery q(m_db);
    q.prepare("SELECT id, name, sort_name FROM artists WHERE id = ?");
    q.addBindValue(id);
    q.exec();
    if (q.next()) {
        a.id       = q.value(0).toInt();
        a.name     = q.value(1).toString();
        a.sortName = q.value(2).toString();
    }
    return a;
}
void Database::updateAlbumFolderCreationDate(int albumId)
{
    QSqlQuery findTrack(m_db);
    findTrack.prepare("SELECT file_path FROM tracks WHERE album_id = ? LIMIT 1");
    findTrack.addBindValue(albumId);
    if (!findTrack.exec() || !findTrack.next()) {
        qDebug() << "No track for album" << albumId;
        return;
    }

    QString filePath = findTrack.value(0).toString();
    QFileInfo fileInfo(filePath);
    QDir albumDir = fileInfo.dir();
    QString folderPath = albumDir.absolutePath();

    struct stat statBuf;
    if (stat(folderPath.toLocal8Bit().constData(), &statBuf) != 0) {
        qWarning() << "stat() failed for folder:" << folderPath << strerror(errno);
        return;
    }

    qint64 creationTime = static_cast<qint64>(statBuf.st_ctime);
    QDateTime dt = QDateTime::fromSecsSinceEpoch(creationTime);
    qDebug() << "Album" << albumId << "folder:" << folderPath << "ctime:" << dt.toString(Qt::ISODate);

    QSqlQuery update(m_db);
    update.prepare("UPDATE albums SET folder_creation_date = ? WHERE id = ?");
    update.addBindValue(creationTime);
    update.addBindValue(albumId);
    update.exec();
}
void Database::backfillAlbumFolderCreationDates()
{
    QSqlQuery q(m_db);
    q.exec("SELECT id FROM albums WHERE folder_creation_date IS NULL");
    while (q.next()) {
        int albumId = q.value(0).toInt();
        updateAlbumFolderCreationDate(albumId);
    }
}
void Database::refreshAllAlbumFolderDates()
{
    qDebug() << "refreshAllAlbumFolderDates: clearing and recomputing all album folder dates";
    // 1. Clear all existing folder creation dates
    QSqlQuery clear(m_db);
    clear.exec("UPDATE albums SET folder_creation_date = NULL");
    if (clear.lastError().isValid())
        qWarning() << "Failed to clear folder_creation_date:" << clear.lastError().text();

    // 2. Recompute for every album
    QSqlQuery q(m_db);
    q.exec("SELECT id FROM albums");
    while (q.next()) {
        int albumId = q.value(0).toInt();
        updateAlbumFolderCreationDate(albumId);
    }
}
