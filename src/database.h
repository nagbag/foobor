#pragma once

#include <QString>
#include <QSqlDatabase>
#include <QList>
#include <QStringList>
#include <QMap>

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
    double rgAlbumGain = 0.0;
    double rgAlbumPeak = 0.0;
    bool   hasRgAlbumGain = false;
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
    double rgTrackGain = 0.0;
    double rgTrackPeak = 0.0;
    bool   hasRgTrackGain = false;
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
                    const QString &genre, const QString &artPath,
                    double rgAlbumGain, double rgAlbumPeak, bool hasRgAlbumGain);
    int upsertTrack(const Track &track);

    // Check if a file needs re-scanning (mtime changed)
    bool trackNeedsUpdate(const QString &filePath, qint64 mtime);

    // Updates the DB-backed fields the tag editor can change without a
    // rescan: title, track/disc number, and mtime (so a later scan doesn't
    // see this file as "changed" and redundantly reprocess it). Single row,
    // no shared-row implications. Returns false if no track has this path.
    bool updateTrackTagFields(const QString &filePath, const QString &title,
                              int trackNumber, int discNumber);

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

    // Same as tracksByAlbum(), filtered to only tracks where artistName
    // appears among that track's (possibly multiple) tagged artists — see
    // setTrackArtists() below. Used when the browser is filtered to a
    // per-track Artist rather than Album Artist, so loading an album into
    // the playlist only queues that artist's tracks.
    QList<Track>  tracksByAlbumForArtist(int albumId, const QString &artistName);

    QList<Track>  allTracks();

    struct BandMember {
        int    id         = -1;
        int    artistId   = -1;   // the band (albumartist)
        QString personName;
        QString instrument;
        int    startYear  = 0;
        int    endYear    = 0;    // 0 = present / open-ended
    };

    struct FeaturedArtist {
        int    id       = -1;
        int    trackId  = -1;
        QString personName;
    };

    Artist artistById(int id);

    // Browser panel queries.
    //
    // getDistinctCombinations: returns one QStringList per unique combination
    // of the requested fields (in field order).  fieldKeys are DB expression
    // keys matching BrowserWidget::fieldName() output:
    //   "album_artist", "artist", "genre", "year", "folder"
    // Results are sorted by the first field, then second, etc.
    QList<QStringList> getDistinctCombinations(const QStringList &fieldKeys);

    // Albums matching a field->value selection from the browser panel.
    // fieldValues: map of fieldKey -> value (all must match).
    // Empty map = show all albums (sorted by year desc).
    QList<Album> albumsByFieldSelection(const QMap<QString, QString> &fieldValues);

    // Albums sorted by folder_creation_date DESC (Recently Added).
    QList<Album> albumsRecentlyAdded(int limit = 100);

    // Albums sorted by year DESC (Recently Released).
    QList<Album> albumsRecentlyReleased(int limit = 100);

    // Sentinel token for the "default variant" priority list, representing
    // the un-suffixed original release. Deliberately not a plain word like
    // "Original" so a user's own suffix can never collide with it.
    static const QString kOriginalToken;

    struct AlbumGroup {
        Album        primary;          // determines this group's position/sort order only
        Album        defaultVariant;   // the variant whose art/title/year/tracks are shown — everything but position
        QList<Album> variants;         // always sorted oldest → newest release
    };

    QList<AlbumGroup> albumGroupsByArtist(int artistId, const QStringList &suffixes,
                                          bool preferFirstRelease = false,
                                          const QStringList &defaultPriority = QStringList());
    QList<AlbumGroup> albumGroupsByFieldSelection(const QMap<QString,QString> &fieldValues,
                                                  const QStringList &suffixes,
                                                  bool preferFirstRelease = false,
                                                  const QStringList &defaultPriority = QStringList());
    QList<AlbumGroup> albumGroupsRecentlyAdded(const QStringList &suffixes,
                                               bool preferFirstRelease = false,
                                               const QStringList &defaultPriority = QStringList(), int limit = 100);
    QList<AlbumGroup> albumGroupsRecentlyReleased(const QStringList &suffixes,
                                                  bool preferFirstRelease = false,
                                                  const QStringList &defaultPriority = QStringList(), int limit = 100);

    struct FeaturedCredit {
        QString personName;
        QString trackTitle;
        QString albumTitle;
        QString bandName;
        int     year = 0;
    };

    QList<FeaturedCredit> featuredCreditsForPerson(const QString &personName);


    struct QueuedScrobble {
        int id = -1;
        QString artist;
        QString track;
        QString album;
        QString albumArtist;
        qint64  timestamp = 0;   // unix seconds, when the track started
    };
    void enqueueScrobble(const QueuedScrobble &s);
    QList<QueuedScrobble> pendingScrobbles();
    void removeQueuedScrobble(int id);

    // Multi-artist tagging: splits a track's Artist tag (by the separator
    // configured in Settings → Library) into individual artist names, each
    // upserted into the artists table and linked via track_artists. Called
    // by Scanner at scan time, after upsertTrack(). Replaces any existing
    // links for this track.
    void setTrackArtists(int trackId, const QStringList &artistNames);

    // Links a single additional artist to a track WITHOUT clearing existing
    // links — unlike setTrackArtists(), which replaces the full set. Used to
    // attribute a band member (from the BANDMEMBERS tag) to tracks released
    // during their tenure, layered on top of whatever setTrackArtists()
    // already established from the ARTIST tag. Safe to call repeatedly for
    // the same (trackId, artistName) pair.
    void addTrackArtistLink(int trackId, const QString &artistName);

    // Post-scan pass, called once by Scanner after every file in a scan has
    // been processed. For every track_artists link (track, artist), if that
    // artist is itself a "band" (has rows in band_members — from its own
    // BANDMEMBERS tag), attributes the track to each member whose tenure
    // covers the track's release year. Covers both a band's own tracks and
    // a track that names a second band via multi-artist tagging (e.g.
    // "Bring Me the Horizon;Babymetal") — runs after the whole library is
    // scanned specifically so it doesn't depend on which band's files got
    // processed first.
    void expandBandMemberAttributions();

    // Band member / featured artist writes
    void upsertBandMembers(int artistId, const QList<BandMember> &members);
    void upsertFeaturedArtists(int trackId, const QStringList &names);

    // Band/person page queries
    QList<BandMember>    membersOfBand(int artistId);
    QList<BandMember>    bandsForPerson(const QString &personName);
    QList<FeaturedArtist> featuredTracksForPerson(const QString &personName);

private:
    void createTables();
    QSqlDatabase m_db;
};
