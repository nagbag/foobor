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
#include <QRegularExpression>
#include <QSettings>

// See database.h — sentinel for "Original" in the default-variant priority list.
const QString Database::kOriginalToken = QStringLiteral("\x01__ORIGINAL__\x01");

Database::Database() {}
Database::~Database() { close(); }

bool Database::open(const QString &path)
{
    m_db = QSqlDatabase::addDatabase("QSQLITE");
    QDir().mkpath(QFileInfo(path).absolutePath());   // first run: the app-data folder does not exist yet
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
    q.exec("DELETE FROM track_artists");
    q.exec("DELETE FROM tracks");
    q.exec("DELETE FROM albums");
    q.exec("DELETE FROM artists");
    // Reset autoincrement counters
    q.exec("DELETE FROM sqlite_sequence WHERE name IN "
           "('artists','albums','tracks','playlists','playlist_tracks')");
}

static void ensureColumn(QSqlDatabase &db, const QString &table,
                         const QString &column, const QString &type)
{
    QSqlQuery pragma(db);
    pragma.exec(QString("PRAGMA table_info(%1)").arg(table));
    bool has = false;
    while (pragma.next())
        if (pragma.value(1).toString() == column) { has = true; break; }
    if (!has) {
        QSqlQuery alter(db);
        alter.exec(QString("ALTER TABLE %1 ADD COLUMN %2 %3").arg(table, column, type));
        if (alter.lastError().isValid())
            qWarning() << "Failed to add" << column << "to" << table << ":" << alter.lastError().text();
    }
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

    q.exec(R"(
    CREATE TABLE IF NOT EXISTS band_members (
        id          INTEGER PRIMARY KEY AUTOINCREMENT,
        artist_id   INTEGER REFERENCES artists(id) ON DELETE CASCADE,
        person_name TEXT NOT NULL,
        instrument  TEXT,
        start_year  INTEGER DEFAULT 0,
        end_year    INTEGER DEFAULT 0
    )
)");

    q.exec(R"(
    CREATE TABLE IF NOT EXISTS featured_artists (
        id          INTEGER PRIMARY KEY AUTOINCREMENT,
        track_id    INTEGER REFERENCES tracks(id) ON DELETE CASCADE,
        person_name TEXT NOT NULL
    )
)");

    q.exec(R"(
    CREATE TABLE IF NOT EXISTS lastfm_scrobble_queue (
        id           INTEGER PRIMARY KEY AUTOINCREMENT,
        artist       TEXT NOT NULL,
        track        TEXT NOT NULL,
        album        TEXT,
        album_artist TEXT,
        timestamp    INTEGER NOT NULL
    )
)");

    // Multi-artist tagging: a track's Artist tag can name more than one
    // artist (split at scan time on the Settings → Library separator).
    // Many-to-many so "A; B" links the track to both A and B without
    // disturbing tracks.artist_id, which stays whatever single "primary"
    // artist the scanner assigns for backward-compatible consumers.
    q.exec(R"(
    CREATE TABLE IF NOT EXISTS track_artists (
        track_id  INTEGER REFERENCES tracks(id)  ON DELETE CASCADE,
        artist_id INTEGER REFERENCES artists(id) ON DELETE CASCADE,
        PRIMARY KEY (track_id, artist_id)
    )
)");

    q.exec("CREATE INDEX IF NOT EXISTS idx_band_members_artist ON band_members(artist_id)");
    q.exec("CREATE INDEX IF NOT EXISTS idx_band_members_person ON band_members(person_name)");
    q.exec("CREATE INDEX IF NOT EXISTS idx_featured_person     ON featured_artists(person_name)");
    q.exec("CREATE INDEX IF NOT EXISTS idx_track_artists_artist ON track_artists(artist_id)");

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

    ensureColumn(m_db, "tracks", "rg_track_gain",     "REAL");
    ensureColumn(m_db, "tracks", "rg_track_peak",     "REAL");
    ensureColumn(m_db, "tracks", "has_rg_track_gain", "INTEGER DEFAULT 0");
    ensureColumn(m_db, "albums", "rg_album_gain",     "REAL");
    ensureColumn(m_db, "albums", "rg_album_peak",     "REAL");
    ensureColumn(m_db, "albums", "has_rg_album_gain", "INTEGER DEFAULT 0");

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
                          const QString &genre, const QString &artPath,
                          double rgAlbumGain, double rgAlbumPeak, bool hasRgAlbumGain)
{
    QSqlQuery find(m_db);
    find.prepare("SELECT id FROM albums WHERE artist_id = ? AND title = ?");
    find.addBindValue(artistId);
    find.addBindValue(title);
    find.exec();
    if (find.next()) {
        int existingId = find.value(0).toInt();

        // Album row already existed — RG tags may have been added/changed
        // since this album was first scanned, so refresh just those fields.
        QSqlQuery update(m_db);
        update.prepare("UPDATE albums SET rg_album_gain = ?, rg_album_peak = ?, "
                       "has_rg_album_gain = ? WHERE id = ?");
        update.addBindValue(rgAlbumGain);
        update.addBindValue(rgAlbumPeak);
        update.addBindValue(hasRgAlbumGain ? 1 : 0);
        update.addBindValue(existingId);
        update.exec();

        return existingId;
    }

    QSqlQuery ins(m_db);
    ins.prepare("INSERT INTO albums (artist_id, title, year, genre, art_path, "
                "rg_album_gain, rg_album_peak, has_rg_album_gain) "
                "VALUES (?, ?, ?, ?, ?, ?, ?, ?)");
    ins.addBindValue(artistId);
    ins.addBindValue(title);
    ins.addBindValue(year);
    ins.addBindValue(genre);
    ins.addBindValue(artPath);
    ins.addBindValue(rgAlbumGain);
    ins.addBindValue(rgAlbumPeak);
    ins.addBindValue(hasRgAlbumGain ? 1 : 0);
    ins.exec();
    return ins.lastInsertId().toInt();
}

int Database::upsertTrack(const Track &t)
{
    QSqlQuery q(m_db);
    q.prepare(R"(
        INSERT INTO tracks
            (album_id, artist_id, title, track_number, disc_number,
             duration_ms, file_path, file_mtime,
             rg_track_gain, rg_track_peak, has_rg_track_gain)
        VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)
        ON CONFLICT(file_path) DO UPDATE SET
            album_id          = excluded.album_id,
            artist_id         = excluded.artist_id,
            title             = excluded.title,
            track_number      = excluded.track_number,
            disc_number       = excluded.disc_number,
            duration_ms       = excluded.duration_ms,
            file_mtime        = excluded.file_mtime,
            rg_track_gain     = excluded.rg_track_gain,
            rg_track_peak     = excluded.rg_track_peak,
            has_rg_track_gain = excluded.has_rg_track_gain
    )");
    q.addBindValue(t.albumId);
    q.addBindValue(t.artistId);
    q.addBindValue(t.title);
    q.addBindValue(t.trackNumber);
    q.addBindValue(t.discNumber);
    q.addBindValue(t.durationMs);
    q.addBindValue(t.filePath);
    q.addBindValue(t.fileMtime);
    q.addBindValue(t.rgTrackGain);
    q.addBindValue(t.rgTrackPeak);
    q.addBindValue(t.hasRgTrackGain ? 1 : 0);
    q.exec();

    if (q.lastError().isValid())
        qWarning() << "upsertTrack error:" << q.lastError().text();

    // Get the track id (works for both insert and update)
    QSqlQuery idq(m_db);
    idq.prepare("SELECT id FROM tracks WHERE file_path = ?");
    idq.addBindValue(t.filePath);
    idq.exec();
    int trackId = idq.next() ? idq.value(0).toInt() : -1;

    QSqlQuery check(m_db);
    check.prepare("SELECT folder_creation_date FROM albums WHERE id = ?");
    check.addBindValue(t.albumId);
    check.exec();
    if (check.next() && check.value(0).isNull()) {
        updateAlbumFolderCreationDate(t.albumId);
    }

    return trackId;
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

bool Database::updateTrackTagFields(const QString &filePath, const QString &title,
                                    int trackNumber, int discNumber)
{
    qint64 mtime = QFileInfo(filePath).lastModified().toSecsSinceEpoch();

    QSqlQuery q(m_db);
    q.prepare("UPDATE tracks SET title = ?, track_number = ?, disc_number = ?, "
              "file_mtime = ? WHERE file_path = ?");
    q.addBindValue(title);
    q.addBindValue(trackNumber);
    q.addBindValue(discNumber);
    q.addBindValue(mtime);
    q.addBindValue(filePath);
    if (!q.exec()) {
        qWarning() << "updateTrackTagFields error:" << q.lastError().text();
        return false;
    }
    return q.numRowsAffected() > 0;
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

    // FqDebug() << "albumsByArtist:" << artistId;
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
    // qDebug() << "albumsByArtist(-2) returning" << list.size() << "albums";
    return list;
}

QList<Track> Database::tracksByAlbum(int albumId)
{
    QList<Track> list;
    QSqlQuery q(m_db);
    q.prepare("SELECT id, artist_id, title, track_number, disc_number, "
              "duration_ms, file_path, play_count, "
              "rg_track_gain, rg_track_peak, has_rg_track_gain FROM tracks "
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
        t.rgTrackGain    = q.value(8).toDouble();
        t.rgTrackPeak    = q.value(9).toDouble();
        t.hasRgTrackGain = q.value(10).toInt() != 0;
        list.append(t);
    }
    return list;
}

// ---------------------------------------------------------------------------
// Same as above, filtered to tracks where artistName is one of this track's
// (possibly several) tagged artists, via track_artists — see setTrackArtists().
QList<Track> Database::tracksByAlbumForArtist(int albumId, const QString &artistName)
{
    QList<Track> list;
    QSqlQuery q(m_db);
    q.prepare(
        "SELECT t.id, t.artist_id, t.title, t.track_number, t.disc_number, "
        "t.duration_ms, t.file_path, t.play_count, "
        "t.rg_track_gain, t.rg_track_peak, t.has_rg_track_gain "
        "FROM tracks t "
        "JOIN track_artists ta ON ta.track_id = t.id "
        "JOIN artists tar ON tar.id = ta.artist_id "
        "WHERE t.album_id = ? AND tar.name = ? "
        "ORDER BY t.disc_number, t.track_number"
        );
    q.addBindValue(albumId);
    q.addBindValue(artistName);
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
        t.rgTrackGain    = q.value(8).toDouble();
        t.rgTrackPeak    = q.value(9).toDouble();
        t.hasRgTrackGain = q.value(10).toInt() != 0;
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
    q.prepare("SELECT id, artist_id, title, year, genre, art_path, "
              "rg_album_gain, rg_album_peak, has_rg_album_gain FROM albums WHERE id = ?");
    q.addBindValue(albumId);
    q.exec();
    if (q.next()) {
        a.id       = q.value(0).toInt();
        a.artistId = q.value(1).toInt();
        a.title    = q.value(2).toString();
        a.year     = q.value(3).toInt();
        a.genre    = q.value(4).toString();
        a.artPath  = q.value(5).toString();
        a.rgAlbumGain    = q.value(6).toDouble();
        a.rgAlbumPeak    = q.value(7).toDouble();
        a.hasRgAlbumGain = q.value(8).toInt() != 0;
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
        // qDebug() << "No track for album" << albumId;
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
    // qDebug() << "Album" << albumId << "folder:" << folderPath << "ctime:" << dt.toString(Qt::ISODate);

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

// ---------------------------------------------------------------------------
// Browser panel queries
// ---------------------------------------------------------------------------

// Maps a fieldKey string to a SQL expression.
// The query always joins tracks -> albums -> artists.
static QString browserFieldExpr(const QString &key)
{
    if (key == "album_artist") return "ar.name";
    // Per-track artist, via track_artists — a track can be tagged with more
    // than one artist (see setTrackArtists()), unlike album_artist which is
    // one value per album. Needs its own join, added conditionally in
    // getDistinctCombinations()/albumsByFieldSelection() below.
    if (key == "artist")       return "ta_ar.name";
    if (key == "genre")        return "al.genre";
    if (key == "year")         return "CAST(al.year AS TEXT)";
    if (key == "folder")
        return "rtrim(t.file_path, replace(t.file_path, '/', ''))";
    return {};
}

// Wraps an artist-name SQL expression in a CASE that strips a leading
// "The " / "A " for sorting purposes only — the SELECTed value (display
// text) is built separately from browserFieldExpr() and never touches this.
// SQLite's LIKE is case-insensitive for ASCII by default, so this catches
// "the ", "THE ", etc. too.
static QString buildArtistSortExpr(const QString &rawExpr, bool stripThe, bool stripA)
{
    if (!stripThe && !stripA) return rawExpr;

    QString caseExpr = "CASE ";
    if (stripThe)
        caseExpr += "WHEN " + rawExpr + " LIKE 'The %' THEN substr(" + rawExpr + ", 5) ";
    if (stripA)
        caseExpr += "WHEN " + rawExpr + " LIKE 'A %' THEN substr(" + rawExpr + ", 3) ";
    caseExpr += "ELSE " + rawExpr + " END";
    return caseExpr;
}

// ---------------------------------------------------------------------------
QList<QStringList> Database::getDistinctCombinations(const QStringList &fieldKeys)
{
    if (fieldKeys.isEmpty()) return {};

    QSettings settings("MusicPlayer", "musicplayer");
    bool stripThe = settings.value("library/artistListStripThe", false).toBool();
    bool stripA   = settings.value("library/artistListStripA", false).toBool();

    // Build SELECT clause: one expression per field.
    QStringList selectParts;
    for (int i = 0; i < fieldKeys.size(); ++i) {
        QString expr = browserFieldExpr(fieldKeys[i]);
        if (expr.isEmpty()) return {};
        selectParts << QString("%1 AS col%2").arg(expr).arg(i);
    }

    // ORDER BY all columns. Album Artist / Artist sort against the
    // normalized expression above (per Settings → Artist list) instead of
    // the raw column, so "The Beatles" can sort under "B" while still
    // displaying as "The Beatles".
    QStringList orderParts;
    for (int i = 0; i < fieldKeys.size(); ++i) {
        bool isArtistField = (fieldKeys[i] == "album_artist" || fieldKeys[i] == "artist");
        orderParts << (isArtistField
                           ? buildArtistSortExpr(browserFieldExpr(fieldKeys[i]), stripThe, stripA)
                           : QString("col%1").arg(i));
    }

    // WHERE: all expressions must be non-null and non-empty.
    QStringList whereParts;
    for (int i = 0; i < fieldKeys.size(); ++i)
        whereParts << QString("col%1 IS NOT NULL AND col%1 != ''").arg(i);

    // "artist" (per-track, possibly multi-valued) needs its own join beyond
    // the standard album_artist one — added only when requested, so tracks
    // with no track_artists rows yet (not rescanned since this feature was
    // added) don't silently disappear from every other browser field.
    QString extraJoin = fieldKeys.contains("artist")
                            ? " JOIN track_artists ta ON ta.track_id = t.id "
                              "JOIN artists ta_ar ON ta_ar.id = ta.artist_id"
                            : QString();

    QString sql = QString(
                      "SELECT DISTINCT %1 "
                      "FROM tracks t "
                      "JOIN albums al ON al.id = t.album_id "
                      "JOIN artists ar ON ar.id = al.artist_id"
                      "%2 "
                      "WHERE %3 "
                      "ORDER BY %4"
                      ).arg(selectParts.join(", "),
                           extraJoin,
                           whereParts.join(" AND "),
                           orderParts.join(", "));

    QSqlQuery q(m_db);
    q.prepare(sql);

    QList<QStringList> result;
    if (q.exec()) {
        while (q.next()) {
            QStringList row;
            for (int i = 0; i < fieldKeys.size(); ++i)
                row << q.value(i).toString();
            result << row;
        }
    } else {
        qWarning() << "getDistinctCombinations error:" << q.lastError().text();
        qWarning() << "SQL was:" << sql;
    }
    return result;
}

// ---------------------------------------------------------------------------
QList<Album> Database::albumsByFieldSelection(const QMap<QString, QString> &fieldValues)
{
    // Base query. Same conditional track_artists join as
    // getDistinctCombinations() — only added when an "artist" filter is
    // actually present in this selection.
    QString sql =
        "SELECT DISTINCT al.id, al.artist_id, al.title, al.year, al.genre, al.art_path "
        "FROM albums al "
        "JOIN artists ar ON ar.id = al.artist_id "
        "JOIN tracks t   ON t.album_id = al.id ";

    if (fieldValues.contains("artist"))
        sql += "JOIN track_artists ta ON ta.track_id = t.id "
               "JOIN artists ta_ar ON ta_ar.id = ta.artist_id ";

    sql += "WHERE 1=1";

    QList<QPair<QString,QString>> bindings; // placeholder name -> value

    int idx = 0;
    for (auto it = fieldValues.constBegin(); it != fieldValues.constEnd(); ++it, ++idx) {
        QString expr = browserFieldExpr(it.key());
        if (expr.isEmpty()) continue;
        QString placeholder = QString(":fv%1").arg(idx);
        sql += QString(" AND %1 = %2").arg(expr, placeholder);
        bindings << qMakePair(placeholder, it.value());
    }

    sql += " ORDER BY al.year DESC, al.title";

    QSqlQuery q(m_db);
    q.prepare(sql);
    for (const auto &b : bindings)
        q.bindValue(b.first, b.second);

    QList<Album> list;
    if (q.exec()) {
        while (q.next()) {
            Album a;
            a.id       = q.value(0).toInt();
            a.artistId = q.value(1).toInt();
            a.title    = q.value(2).toString();
            a.year     = q.value(3).toInt();
            a.genre    = q.value(4).toString();
            a.artPath  = q.value(5).toString();
            list << a;
        }
    } else {
        qWarning() << "albumsByFieldSelection error:" << q.lastError().text();
    }
    return list;
}

// ---------------------------------------------------------------------------
QList<Album> Database::albumsRecentlyAdded(int limit)
{
    QSqlQuery q(m_db);
    q.prepare(
        "SELECT id, artist_id, title, year, genre, art_path "
        "FROM albums "
        "ORDER BY folder_creation_date DESC NULLS LAST, title "
        "LIMIT :lim"
        );
    q.bindValue(":lim", limit);

    QList<Album> list;
    if (q.exec()) {
        while (q.next()) {
            Album a;
            a.id       = q.value(0).toInt();
            a.artistId = q.value(1).toInt();
            a.title    = q.value(2).toString();
            a.year     = q.value(3).toInt();
            a.genre    = q.value(4).toString();
            a.artPath  = q.value(5).toString();
            list << a;
        }
    }
    return list;
}

// ---------------------------------------------------------------------------
QList<Album> Database::albumsRecentlyReleased(int limit)
{
    QSqlQuery q(m_db);
    q.prepare(
        "SELECT id, artist_id, title, year, genre, art_path "
        "FROM albums "
        "WHERE year > 0 "
        "ORDER BY year DESC, title "
        "LIMIT :lim"
        );
    q.bindValue(":lim", limit);

    QList<Album> list;
    if (q.exec()) {
        while (q.next()) {
            Album a;
            a.id       = q.value(0).toInt();
            a.artistId = q.value(1).toInt();
            a.title    = q.value(2).toString();
            a.year     = q.value(3).toInt();
            a.genre    = q.value(4).toString();
            a.artPath  = q.value(5).toString();
            list << a;
        }
    }
    return list;
}
void Database::upsertBandMembers(int artistId, const QList<BandMember> &members)
{
    // Wipe existing entries for this band and rewrite — simplest safe approach
    // since BANDMEMBERS is album-level and may vary across albums.
    // If you want per-album granularity you'd key on (artist_id, album_id) instead.
    QSqlQuery del(m_db);
    del.prepare("DELETE FROM band_members WHERE artist_id = ?");
    del.addBindValue(artistId);
    del.exec();

    for (const BandMember &m : members) {
        QSqlQuery ins(m_db);
        ins.prepare(
            "INSERT INTO band_members (artist_id, person_name, instrument, start_year, end_year)"
            " VALUES (?, ?, ?, ?, ?)"
            );
        ins.addBindValue(artistId);
        ins.addBindValue(m.personName);
        ins.addBindValue(m.instrument);
        ins.addBindValue(m.startYear);
        ins.addBindValue(m.endYear);
        ins.exec();
    }
}

void Database::upsertFeaturedArtists(int trackId, const QStringList &names)
{
    QSqlQuery del(m_db);
    del.prepare("DELETE FROM featured_artists WHERE track_id = ?");
    del.addBindValue(trackId);
    del.exec();

    for (const QString &name : names) {
        QSqlQuery ins(m_db);
        ins.prepare("INSERT INTO featured_artists (track_id, person_name) VALUES (?, ?)");
        ins.addBindValue(trackId);
        ins.addBindValue(name);
        ins.exec();
    }
}

void Database::enqueueScrobble(const QueuedScrobble &s)
{
    QSqlQuery q(m_db);
    q.prepare("INSERT INTO lastfm_scrobble_queue (artist, track, album, album_artist, timestamp) "
              "VALUES (?, ?, ?, ?, ?)");
    q.addBindValue(s.artist);
    q.addBindValue(s.track);
    q.addBindValue(s.album);
    q.addBindValue(s.albumArtist);
    q.addBindValue(s.timestamp);
    q.exec();
}

QList<Database::QueuedScrobble> Database::pendingScrobbles()
{
    QList<QueuedScrobble> list;
    QSqlQuery q("SELECT id, artist, track, album, album_artist, timestamp "
                "FROM lastfm_scrobble_queue ORDER BY timestamp", m_db);
    while (q.next()) {
        QueuedScrobble s;
        s.id          = q.value(0).toInt();
        s.artist      = q.value(1).toString();
        s.track       = q.value(2).toString();
        s.album       = q.value(3).toString();
        s.albumArtist = q.value(4).toString();
        s.timestamp   = q.value(5).toLongLong();
        list << s;
    }
    return list;
}

void Database::removeQueuedScrobble(int id)
{
    QSqlQuery q(m_db);
    q.prepare("DELETE FROM lastfm_scrobble_queue WHERE id = ?");
    q.addBindValue(id);
    q.exec();
}

// ---------------------------------------------------------------------------
// Multi-artist tagging — see database.h and the track_artists table above.
void Database::setTrackArtists(int trackId, const QStringList &artistNames)
{
    QSqlQuery del(m_db);
    del.prepare("DELETE FROM track_artists WHERE track_id = ?");
    del.addBindValue(trackId);
    del.exec();

    for (const QString &rawName : artistNames) {
        QString name = rawName.trimmed();
        if (name.isEmpty()) continue;

        // Same artists table as album_artist / band members — an artist
        // named identically in both contexts naturally resolves to one row.
        int artistId = upsertArtist(name);

        QSqlQuery ins(m_db);
        ins.prepare("INSERT OR IGNORE INTO track_artists (track_id, artist_id) VALUES (?, ?)");
        ins.addBindValue(trackId);
        ins.addBindValue(artistId);
        ins.exec();
    }
}

// ---------------------------------------------------------------------------
void Database::addTrackArtistLink(int trackId, const QString &artistName)
{
    QString name = artistName.trimmed();
    if (name.isEmpty()) return;

    int artistId = upsertArtist(name);

    QSqlQuery ins(m_db);
    ins.prepare("INSERT OR IGNORE INTO track_artists (track_id, artist_id) VALUES (?, ?)");
    ins.addBindValue(trackId);
    ins.addBindValue(artistId);
    ins.exec();
}

// ---------------------------------------------------------------------------
void Database::expandBandMemberAttributions()
{
    QSqlQuery q(m_db);
    q.exec(
        "SELECT ta.track_id, ta.artist_id, al.year "
        "FROM track_artists ta "
        "JOIN tracks t  ON t.id  = ta.track_id "
        "JOIN albums al ON al.id = t.album_id "
        "WHERE al.year > 0"
        );

    // Snapshot first — addTrackArtistLink() below writes to track_artists,
    // and mutating that table while a query over it is still open isn't safe.
    QList<int> trackIds, artistIds, years;
    while (q.next()) {
        trackIds  << q.value(0).toInt();
        artistIds << q.value(1).toInt();
        years     << q.value(2).toInt();
    }

    for (int i = 0; i < trackIds.size(); ++i) {
        QList<BandMember> members = membersOfBand(artistIds[i]);
        if (members.isEmpty()) continue;   // not a "band" (no recorded members) — nothing to expand

        for (const BandMember &m : members) {
            bool beforeStart = (m.startYear > 0 && years[i] < m.startYear);
            bool afterEnd    = (m.endYear   > 0 && years[i] > m.endYear);
            if (!beforeStart && !afterEnd)
                addTrackArtistLink(trackIds[i], m.personName);
        }
    }
}

QList<Database::BandMember> Database::membersOfBand(int artistId)
{
    QList<BandMember> list;
    QSqlQuery q(m_db);
    q.prepare("SELECT id, person_name, instrument, start_year, end_year"
              " FROM band_members WHERE artist_id = ?"
              " ORDER BY start_year, person_name");
    q.addBindValue(artistId);
    q.exec();
    while (q.next()) {
        BandMember m;
        m.id         = q.value(0).toInt();
        m.artistId   = artistId;
        m.personName = q.value(1).toString();
        m.instrument = q.value(2).toString();
        m.startYear  = q.value(3).toInt();
        m.endYear    = q.value(4).toInt();
        list << m;
    }
    return list;
}

QList<Database::BandMember> Database::bandsForPerson(const QString &personName)
{
    QList<BandMember> list;
    QSqlQuery q(m_db);
    q.prepare(
        "SELECT bm.id, bm.artist_id, bm.instrument, bm.start_year, bm.end_year"
        " FROM band_members bm"
        " WHERE bm.person_name = ?"
        " ORDER BY bm.start_year"
        );
    q.addBindValue(personName);
    q.exec();
    while (q.next()) {
        BandMember m;
        m.id         = q.value(0).toInt();
        m.artistId   = q.value(1).toInt();
        m.personName = personName;
        m.instrument = q.value(2).toString();
        m.startYear  = q.value(3).toInt();
        m.endYear    = q.value(4).toInt();
        list << m;
    }
    return list;
}

QList<Database::FeaturedArtist> Database::featuredTracksForPerson(const QString &personName)
{
    QList<FeaturedArtist> list;
    QSqlQuery q(m_db);
    q.prepare("SELECT id, track_id FROM featured_artists WHERE person_name = ?");
    q.addBindValue(personName);
    q.exec();
    while (q.next()) {
        FeaturedArtist f;
        f.id         = q.value(0).toInt();
        f.trackId    = q.value(1).toInt();
        f.personName = personName;
        list << f;
    }
    return list;
}
QList<Database::FeaturedCredit> Database::featuredCreditsForPerson(const QString &personName)
{
    QList<FeaturedCredit> list;
    QSqlQuery q(m_db);
    q.prepare(
        "SELECT fa.person_name, t.title, al.title, ar.name, al.year "
        "FROM featured_artists fa "
        "JOIN tracks  t  ON t.id  = fa.track_id "
        "JOIN albums  al ON al.id = t.album_id "
        "JOIN artists ar ON ar.id = al.artist_id "
        "WHERE fa.person_name = ? "
        "ORDER BY al.year, ar.name, al.title"
        );
    q.addBindValue(personName);
    q.exec();
    while (q.next()) {
        FeaturedCredit c;
        c.personName  = q.value(0).toString();
        c.trackTitle  = q.value(1).toString();
        c.albumTitle  = q.value(2).toString();
        c.bandName    = q.value(3).toString();
        c.year        = q.value(4).toInt();
        list << c;
    }
    return list;
}

// ---------------------------------------------------------------------------
// Album variant grouping
// ---------------------------------------------------------------------------

// Strip known variant suffixes and surrounding brackets/whitespace, and
// record which suffixes were actually removed (matchedOut) so callers can
// rank variants by suffix identity, not just release date.
// "Erra (Deluxe Edition)" → "Erra", matchedOut = ["Deluxe Edition"]
// "Erra (Deluxe Edition) (Remastered)" → "Erra"  (strips iteratively, both recorded)
static QString stripVariantSuffixes(const QString &title, const QStringList &suffixes,
                                    QStringList *matchedOut = nullptr)
{
    QString result = title;
    bool stripped = true;
    while (stripped) {
        stripped = false;
        for (const QString &suffix : suffixes) {
            // Match " (suffix)" or " [suffix]" at end, case-insensitive
            QRegularExpression re(
                QString("\\s*[\\(\\[]\\s*%1\\s*[\\)\\]]\\s*$")
                    .arg(QRegularExpression::escape(suffix)),
                QRegularExpression::CaseInsensitiveOption);
            QString candidate = result;
            candidate.remove(re);
            if (candidate != result) {
                result = candidate.trimmed();
                if (matchedOut) *matchedOut << suffix;
                stripped = true;
            }
        }
    }
    return result;
}

static QList<Database::AlbumGroup> groupAlbums(const QList<Album> &albums,
                                               const QStringList &suffixes,
                                               bool preferFirstRelease,
                                               const QStringList &defaultPriority)
{
    if (suffixes.isEmpty()) {
        // No grouping — every album is its own group
        QList<Database::AlbumGroup> groups;
        for (const Album &a : albums) {
            Database::AlbumGroup g;
            g.primary        = a;
            g.defaultVariant = a;
            g.variants << a;
            groups << g;
        }
        return groups;
    }

    // matchedSuffixes: which suffix(es) this specific variant's title matched
    // during stripping — empty means it's the un-suffixed "Original" release.
    // Drives pickDefault() below; releaseOrderLess/pickByRelease don't touch it.
    struct IndexedAlbum { Album album; int index; QStringList matchedSuffixes; };

    // Map (artistId, strippedTitle) → variants seen so far, each tagged with
    // its position in the caller's already-sorted 'albums' list (year DESC,
    // folder_creation_date DESC — whatever that particular query's order means).
    QList<QPair<QString, QList<IndexedAlbum>>> ordered;
    QMap<QString, int> keyToIndex;

    for (int i = 0; i < albums.size(); ++i) {
        const Album &a = albums[i];
        QStringList matched;
        QString stripped = stripVariantSuffixes(a.title, suffixes, &matched);
        QString key = QString("%1\x01%2").arg(a.artistId).arg(stripped.toLower());
        if (!keyToIndex.contains(key)) {
            keyToIndex[key] = ordered.size();
            ordered << qMakePair(key, QList<IndexedAlbum>{});
        }
        ordered[keyToIndex[key]].second << IndexedAlbum{a, i, matched};
    }

    // Canonical release order for a group's variants: known years ascending
    // (oldest → newest), unknown years last, ties broken by shortest title
    // then alphabetical. This is what the right-click menu displays, and
    // it's also what primary gets picked from below — so "first" always
    // means the same thing everywhere: earliest known release.
    auto releaseOrderLess = [](const IndexedAlbum &a, const IndexedAlbum &b) {
        bool aKnown = a.album.year > 0, bKnown = b.album.year > 0;
        if (aKnown != bKnown) return aKnown;
        if (aKnown && a.album.year != b.album.year)
            return a.album.year < b.album.year;
        if (a.album.title.length() != b.album.title.length())
            return a.album.title.length() < b.album.title.length();
        return a.album.title < b.album.title;
    };

    // From a list already sorted by releaseOrderLess, pick the earliest
    // (preferFirst=true) or latest (preferFirst=false) variant that actually
    // has a known year — falling back to the plain first/last element only
    // if every variant in the group has an unknown year.
    auto pickByRelease = [](const QList<IndexedAlbum> &sorted, bool preferFirst) -> const IndexedAlbum& {
        if (preferFirst) return sorted.first();
        for (int i = sorted.size() - 1; i >= 0; --i)
            if (sorted[i].album.year > 0) return sorted[i];
        return sorted.last();
    };

    // Picks the default (shown/played) variant per the user's ranked
    // priority list: walk it top to bottom, first token with a match in
    // this group wins. kOriginalToken matches the first variant with no
    // matched suffixes at all; any other token matches the first variant
    // whose matchedSuffixes contains it (case-insensitive). 'sorted' is
    // already release-order, so ties on the same token (e.g. two
    // "Remastered" reissues) resolve to the earlier release. Falls back to
    // sorted.first() if the list is empty or nothing in it matches.
    auto pickDefault = [&defaultPriority](const QList<IndexedAlbum> &sorted) -> const IndexedAlbum& {
        for (const QString &token : defaultPriority) {
            if (token == Database::kOriginalToken) {
                for (const IndexedAlbum &ia : sorted)
                    if (ia.matchedSuffixes.isEmpty())
                        return ia;
            } else {
                for (const IndexedAlbum &ia : sorted)
                    if (ia.matchedSuffixes.contains(token, Qt::CaseInsensitive))
                        return ia;
            }
        }
        return sorted.first();
    };

    QList<QPair<int, Database::AlbumGroup>> positioned;

    for (auto &pair : ordered) {
        QList<IndexedAlbum> &members = pair.second;
        std::sort(members.begin(), members.end(), releaseOrderLess);

        const IndexedAlbum &primaryVariant = pickByRelease(members, preferFirstRelease);
        const IndexedAlbum &defaultVariant = pickDefault(members);

        Database::AlbumGroup g;
        g.primary        = primaryVariant.album;
        g.defaultVariant = defaultVariant.album;
        for (const IndexedAlbum &ia : members)
            g.variants << ia.album;

        // The group's slot in the grid follows wherever its primary variant
        // ranked in the caller's original sorted list — entirely independent
        // of the default-variant priority list, so re-ranking it never
        // moves the tile.
        positioned << qMakePair(primaryVariant.index, g);
    }

    std::sort(positioned.begin(), positioned.end(),
              [](const QPair<int, Database::AlbumGroup> &a,
                 const QPair<int, Database::AlbumGroup> &b) {
                  return a.first < b.first;
              });

    QList<Database::AlbumGroup> groups;
    for (auto &p : positioned)
        groups << p.second;
    return groups;
}

QList<Database::AlbumGroup> Database::albumGroupsByArtist(int artistId,
                                                          const QStringList &suffixes,
                                                          bool preferFirstRelease,
                                                          const QStringList &defaultPriority)
{
    return groupAlbums(albumsByArtist(artistId), suffixes, preferFirstRelease, defaultPriority);
}

QList<Database::AlbumGroup> Database::albumGroupsByFieldSelection(
    const QMap<QString,QString> &fieldValues, const QStringList &suffixes,
    bool preferFirstRelease, const QStringList &defaultPriority)
{
    return groupAlbums(albumsByFieldSelection(fieldValues), suffixes, preferFirstRelease, defaultPriority);
}

QList<Database::AlbumGroup> Database::albumGroupsRecentlyAdded(
    const QStringList &suffixes, bool preferFirstRelease, const QStringList &defaultPriority, int limit)
{
    return groupAlbums(albumsRecentlyAdded(limit), suffixes, preferFirstRelease, defaultPriority);
}

QList<Database::AlbumGroup> Database::albumGroupsRecentlyReleased(
    const QStringList &suffixes, bool preferFirstRelease, const QStringList &defaultPriority, int limit)
{
    return groupAlbums(albumsRecentlyReleased(limit), suffixes, preferFirstRelease, defaultPriority);
}
