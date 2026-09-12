#include "scanner.h"

#include <QDir>
#include <QFileInfo>
#include <QDateTime>
#include <QDebug>
#include <QStandardPaths>
#include <QCryptographicHash>
#include <QFile>
#include <QSettings>

// TagLib headers
#include <taglib/fileref.h>
#include <taglib/tag.h>
#include <taglib/audioproperties.h>
#include <taglib/tstring.h>
#include <taglib/tpropertymap.h>

// Format-specific headers for album art extraction
#include <taglib/mpegfile.h>
#include <taglib/id3v2tag.h>
#include <taglib/attachedpictureframe.h>
#include <taglib/flacfile.h>
#include <taglib/mp4file.h>
#include <taglib/mp4coverart.h>

const QStringList Scanner::s_audioExtensions = {
    "mp3", "flac", "ogg", "opus", "m4a", "aac", "wav", "wv", "ape", "mpc"
};

Scanner::Scanner(Database *db, QObject *parent)
    : QObject(parent), m_db(db)
{}

void Scanner::scan(const QStringList &directories, ScanMode mode)
{
    m_scanMode = mode;

    QStringList audioFiles;
    for (const QString &dir : directories)
        scanDirectory(dir, audioFiles);

    emit scanStarted(audioFiles.size());

    int added = 0, updated = 0;
    for (const QString &path : audioFiles) {
        processFile(path, added, updated);
        emit fileScanned(path);
    }

    emit scanFinished(added, updated);
}

void Scanner::scanDirectory(const QString &path, QStringList &audioFiles)
{
    QDir dir(path);
    if (!dir.exists()) {
        emit errorOccurred("Directory does not exist: " + path);
        return;
    }

    const auto subdirs = dir.entryList(QDir::Dirs | QDir::NoDotAndDotDot);
    for (const QString &sub : subdirs)
        scanDirectory(dir.filePath(sub), audioFiles);

    for (const QString &ext : s_audioExtensions) {
        const auto files = dir.entryList({"*." + ext}, QDir::Files);
        for (const QString &file : files)
            audioFiles.append(dir.filePath(file));
    }
}

// ---------------------------------------------------------------------------
// Extract album art bytes from the file, return empty QByteArray if none found
// ---------------------------------------------------------------------------
static QByteArray extractArtData(const QString &filePath)
{
    const std::string path = filePath.toUtf8().constData();
    const QString ext = QFileInfo(filePath).suffix().toLower();

    if (ext == "mp3") {
        TagLib::MPEG::File f(path.c_str());
        if (f.ID3v2Tag()) {
            auto frames = f.ID3v2Tag()->frameListMap()["APIC"];
            if (!frames.isEmpty()) {
                auto *pic = dynamic_cast<TagLib::ID3v2::AttachedPictureFrame*>(frames.front());
                if (pic) {
                    auto data = pic->picture();
                    return QByteArray(data.data(), static_cast<int>(data.size()));
                }
            }
        }
    } else if (ext == "flac") {
        TagLib::FLAC::File f(path.c_str());
        const auto &pics = f.pictureList();
        if (!pics.isEmpty()) {
            auto data = pics.front()->data();
            return QByteArray(data.data(), static_cast<int>(data.size()));
        }
    } else if (ext == "m4a" || ext == "aac") {
        TagLib::MP4::File f(path.c_str());
        if (f.tag()) {
            auto &items = f.tag()->itemMap();
            if (items.contains("covr")) {
                auto covers = items["covr"].toCoverArtList();
                if (!covers.isEmpty()) {
                    auto data = covers.front().data();
                    return QByteArray(data.data(), static_cast<int>(data.size()));
                }
            }
        }
    }
    // OGG/Opus: embedded art is less common, skip for now
    return {};
}

// ---------------------------------------------------------------------------
// Save art bytes to cache, return the saved file path (or empty if failed)
// ---------------------------------------------------------------------------
static QString saveArtToCache(const QByteArray &data, const QString &albumArtist,
                              const QString &albumTitle)
{
    if (data.isEmpty()) return {};

    QString cacheDir = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation)
                       + "/artcache";
    QDir().mkpath(cacheDir);

    // Use a hash of artist+album as filename so we don't re-save duplicates
    QString key = albumArtist + "|" + albumTitle;
    QString hash = QCryptographicHash::hash(key.toUtf8(), QCryptographicHash::Md5).toHex();
    QString path = cacheDir + "/" + hash + ".jpg";

    if (!QFile::exists(path)) {
        QFile f(path);
        if (f.open(QIODevice::WriteOnly))
            f.write(data);
    }

    return path;
}

// Parses a ReplayGain tag value like "-6.50 dB" into a double.
static bool parseReplayGainDb(const QString &raw, double &outDb)
{
    QString s = raw.trimmed();
    s.remove("dB", Qt::CaseInsensitive);
    bool ok = false;
    double v = s.trimmed().toDouble(&ok);
    if (ok) outDb = v;
    return ok;
}

// Splits a raw Artist tag on the user's configured multi-artist separator
// (Settings → Library → Multi-artist tagging), trimming each result and
// dropping empties. Used both for track_artists (Database::setTrackArtists)
// and featured-artist detection below — same tag, same split, so changing
// the separator affects both consistently instead of one silently staying
// hardcoded to ";" while the other becomes configurable.
static QStringList splitArtistTag(const QString &raw)
{
    QSettings s("MusicPlayer", "musicplayer");
    QString sep = s.value("library/multiArtistSeparator", ";").toString();
    if (sep.isEmpty()) sep = ";";   // guard against an accidentally-blanked setting

    QStringList parts;
    for (const QString &part : raw.split(sep, Qt::SkipEmptyParts)) {
        QString trimmed = part.trimmed();
        if (!trimmed.isEmpty())
            parts << trimmed;
    }
    return parts;
}

static QList<Database::BandMember> parseBandMembers(int artistId, const QString &raw)
{
    QList<Database::BandMember> result;
    for (const QString &line : raw.split('\n', Qt::SkipEmptyParts)) {
        QStringList parts = line.trimmed().split('|');
        if (parts.size() < 2) continue;

        QString personName = parts[0].trimmed();
        QString instrument = (parts.size() >= 3) ? parts[1].trimmed() : QString();
        QString dates      = parts.back().trimmed();

        // Split comma-separated ranges: "2016–2018, 2018–2019" → two entries
        for (const QString &segment : dates.split(',', Qt::SkipEmptyParts)) {
            QString normDates = segment.trimmed();
            normDates.replace(QChar(0x2013), '-');  // en dash –
            normDates.replace(QChar(0x2014), '-');  // em dash —

            Database::BandMember m;
            m.artistId   = artistId;
            m.personName = personName;
            m.instrument = instrument;

            if (normDates.contains('-')) {
                QStringList d = normDates.split('-');
                m.startYear = d[0].trimmed().toInt();
                m.endYear   = (d.size() > 1 && !d[1].trimmed().isEmpty())
                                ? d[1].trimmed().toInt() : 0;
            } else {
                m.startYear = normDates.toInt();
                m.endYear   = m.startYear;
            }
            result << m;
        }
    }
    return result;
}
// ---------------------------------------------------------------------------
void Scanner::processFile(const QString &filePath, int &added, int &updated)
{
    QFileInfo info(filePath);
    qint64 mtime = info.lastModified().toSecsSinceEpoch();

    bool needsUpdate = (m_scanMode == HardScan) || m_db->trackNeedsUpdate(filePath, mtime);
    if (!needsUpdate)
        return;

    TagLib::FileRef ref(filePath.toUtf8().constData());
    if (ref.isNull() || !ref.tag()) {
        qWarning() << "TagLib could not read:" << filePath;
        return;
    }

    auto toQ = [](const TagLib::String &s) {
        return QString::fromStdString(s.to8Bit(true));
    };

    // Use the property map to get ALBUMARTIST (falls back to ARTIST if absent)
    TagLib::PropertyMap props = ref.file()->properties();

    auto getProp = [&](const char *key) -> QString {
        auto it = props.find(key);
        if (it != props.end() && !it->second.isEmpty())
            return toQ(it->second.front());
        return {};
    };

    QString albumArtist = getProp("ALBUMARTIST");
    if (albumArtist.isEmpty())
        albumArtist = getProp("ALBUM ARTIST"); // alternate tag name
    if (albumArtist.isEmpty())
        albumArtist = toQ(ref.tag()->artist());
    if (albumArtist.isEmpty())
        albumArtist = "Unknown Artist";

    QString trackArtist = toQ(ref.tag()->artist());
    if (trackArtist.isEmpty())
        trackArtist = albumArtist;

    QString albumTitle = toQ(ref.tag()->album());
    QString trackTitle = toQ(ref.tag()->title());

    if (albumTitle.isEmpty()) albumTitle = "Unknown Album";
    if (trackTitle.isEmpty()) trackTitle = info.baseName();

    int year        = static_cast<int>(ref.tag()->year());
    int trackNumber = static_cast<int>(ref.tag()->track());
    QString genre   = toQ(ref.tag()->genre());

    int discNumber = 1;
    QString discStr = getProp("DISCNUMBER");
    if (!discStr.isEmpty())
        discNumber = discStr.split('/').first().toInt();

    int durationMs = 0;
    if (ref.audioProperties())
        durationMs = ref.audioProperties()->lengthInMilliseconds();

    double rgTrackGain = 0.0, rgTrackPeak = 0.0;
    bool hasRgTrackGain = parseReplayGainDb(getProp("REPLAYGAIN_TRACK_GAIN"), rgTrackGain);
    parseReplayGainDb(getProp("REPLAYGAIN_TRACK_PEAK"), rgTrackPeak);

    double rgAlbumGain = 0.0, rgAlbumPeak = 0.0;
    bool hasRgAlbumGain = parseReplayGainDb(getProp("REPLAYGAIN_ALBUM_GAIN"), rgAlbumGain);
    parseReplayGainDb(getProp("REPLAYGAIN_ALBUM_PEAK"), rgAlbumPeak);

    // Extract and cache album art
    QByteArray artData = extractArtData(filePath);
    QString artPath    = saveArtToCache(artData, albumArtist, albumTitle);

    int artistId = m_db->upsertArtist(albumArtist);
    int albumId  = m_db->upsertAlbum(artistId, albumTitle, year, genre, artPath,
                                    rgAlbumGain, rgAlbumPeak, hasRgAlbumGain);

    Track t;
    t.albumId     = albumId;
    t.artistId    = artistId;
    t.title       = trackTitle;
    t.trackNumber = trackNumber;
    t.discNumber  = discNumber;
    t.durationMs  = durationMs;
    t.filePath    = filePath;
    t.fileMtime   = mtime;
    t.rgTrackGain    = rgTrackGain;
    t.rgTrackPeak    = rgTrackPeak;
    t.hasRgTrackGain = hasRgTrackGain;

    bool isNew = m_db->trackNeedsUpdate(filePath, mtime);
    int trackId = m_db->upsertTrack(t);

    // BANDMEMBERS tag → band_members table. Kept in scope below (as
    // parsedBandMembers) so the same parsed list also drives per-track
    // artist attribution further down — see the tenure-matching loop after
    // setTrackArtists().
    QString bandMembersRaw = getProp("BANDMEMBERS");
    QList<Database::BandMember> parsedBandMembers;
    if (!bandMembersRaw.isEmpty()) {
        parsedBandMembers = parseBandMembers(artistId, bandMembersRaw);
        if (!parsedBandMembers.isEmpty())
            m_db->upsertBandMembers(artistId, parsedBandMembers);
    }

    // Split once, reused for both track_artists (multi-artist tagging) and
    // featured-artist detection just below.
    QString artistTag = getProp("ARTIST");
    if (artistTag.isEmpty()) artistTag = trackArtist;
    QStringList artistParts = splitArtistTag(artistTag);

    // Multi-artist tagging: every named artist gets linked to this track via
    // track_artists, so each is separately browsable under the Artist field
    // and loading an album under one only queues that artist's track(s).
    // Must run BEFORE band-member attribution below — this call clears and
    // replaces this track's links, so anything added afterwards survives,
    // but anything added before would be wiped.
    if (trackId != -1 && !artistParts.isEmpty())
        m_db->setTrackArtists(trackId, artistParts);

    // Band-member attribution: someone named in BANDMEMBERS whose tenure
    // (e.g. "2004–present") covers this track's release year is credited as
    // an artist on it too — same in/out tenure check as
    // ArtistInfoWidget::activeInYear, just applied at scan time instead of
    // render time. Skipped entirely when the year is unknown (0) — no year
    // means no way to test tenure. addTrackArtistLink() (not
    // setTrackArtists()) layers this on top of the ARTIST-tag links above
    // rather than replacing them. Because every track in an album goes
    // through this same check independently, a qualifying album ends up
    // with every one of its tracks attributed to that person, not just one
    // song — that's what makes this "whole releases," not "features on."
    if (trackId != -1 && year > 0) {
        for (const Database::BandMember &m : parsedBandMembers) {
            bool beforeStart = (m.startYear > 0 && year < m.startYear);
            bool afterEnd    = (m.endYear   > 0 && year > m.endYear);
            if (!beforeStart && !afterEnd)
                m_db->addTrackArtistLink(trackId, m.personName);
        }
    }

    // Featured artists: ARTIST tag entries that aren't the album artist
    QStringList featured;
    for (const QString &a : artistParts)
        if (a.compare(albumArtist, Qt::CaseInsensitive) != 0)
            featured << a;
    if (trackId != -1 && !featured.isEmpty())
        m_db->upsertFeaturedArtists(trackId, featured);

    if (isNew) ++added; else ++updated;
}
