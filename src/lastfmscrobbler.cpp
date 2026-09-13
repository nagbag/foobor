#include "lastfmscrobbler.h"
#include "titleformat.h"

#include <QSettings>
#include <QUrl>
#include <QUrlQuery>
#include <QNetworkRequest>
#include <QNetworkReply>
#include <QJsonDocument>
#include <QJsonObject>
#include <QCryptographicHash>
#include <QDesktopServices>
#include <QDateTime>

static const char *kApiUrl = "http://ws.audioscrobbler.com/2.0/";

LastfmScrobbler::LastfmScrobbler(Database *db, QObject *parent)
    : QObject(parent), m_db(db)
{
    m_scrobbleTimer.setSingleShot(true);
    connect(&m_scrobbleTimer, &QTimer::timeout, this, [this]{
        if (!m_scrobblePending) return;
        m_scrobblePending = false;
        doScrobble(m_pendingArtist, m_pendingTrack, m_pendingAlbum,
                   m_pendingAlbumArtist, m_pendingTrackStartUnix);
    });
}

// ---------------------------------------------------------------------------
void LastfmScrobbler::loadSettings()
{
    QSettings s("MusicPlayer", "musicplayer");
    m_sessionKey = s.value("lastfm/sessionKey").toString();
    m_username   = s.value("lastfm/username").toString();
    m_enabled    = s.value("lastfm/enabled", false).toBool();
    m_nowPlayingEnabled = s.value("lastfm/nowPlaying", true).toBool();

    m_artistFormat      = s.value("lastfm/artistFormat", "%artist%").toString();
    m_albumArtistFormat = s.value("lastfm/albumArtistFormat", "%albumartist%").toString();
    m_albumFormat       = s.value("lastfm/albumFormat", "%album%").toString();
    m_titleFormat       = s.value("lastfm/titleFormat", "%title%").toString();
    m_mbidFormat        = s.value("lastfm/mbidFormat", "%musicbrainz_trackid%").toString();
    m_skipFormat        = s.value("lastfm/skipFormat", "").toString();

    m_apiKey    = s.value("lastfm/apiKey").toString();
    m_apiSecret = s.value("lastfm/apiSecret").toString();

    if (!m_sessionKey.isEmpty())
        flushQueue();
}

// ---------------------------------------------------------------------------
// Signing: sort params by key, concat key+value pairs, append the shared
// secret, MD5. QMap iterates in key order already, so no separate sort step.
QString LastfmScrobbler::sign(QMap<QString,QString> params) const
{
    QString concat;
    for (auto it = params.constBegin(); it != params.constEnd(); ++it)
        concat += it.key() + it.value();
    concat += m_apiSecret;
    return QString(QCryptographicHash::hash(concat.toUtf8(), QCryptographicHash::Md5).toHex());
}

// ---------------------------------------------------------------------------
// Auth flow
// ---------------------------------------------------------------------------
void LastfmScrobbler::requestAuthorization()
{
    if (m_apiKey.isEmpty() || m_apiSecret.isEmpty()) {
        emit authenticationFailed("Enter your Last.fm API key and shared secret first.");
        return;
    }
    QUrl url(kApiUrl);
    QUrlQuery q;
    q.addQueryItem("method",  "auth.getToken");
    q.addQueryItem("api_key", m_apiKey);
    q.addQueryItem("format",  "json");
    url.setQuery(q);

    QNetworkReply *reply = m_net.get(QNetworkRequest(url));
    connect(reply, &QNetworkReply::finished, this, [this, reply]{
        reply->deleteLater();
        QJsonObject obj = QJsonDocument::fromJson(reply->readAll()).object();
        QString token = obj.value("token").toString();
        if (token.isEmpty()) {
            emit authenticationFailed("Could not get a request token from Last.fm.");
            return;
        }
        m_pendingToken = token;
        QDesktopServices::openUrl(
            QUrl(QString("https://www.last.fm/api/auth/?api_key=%1&token=%2").arg(m_apiKey, token)));
    });
}

void LastfmScrobbler::confirmAuthorization()
{
    if (m_pendingToken.isEmpty()) {
        emit authenticationFailed("Click \"Request authorization\" first.");
        return;
    }

    QMap<QString,QString> params;
    params["method"]  = "auth.getSession";
    params["api_key"] = m_apiKey;
    params["token"]   = m_pendingToken;
    QString sig = sign(params);

    QUrl url(kApiUrl);
    QUrlQuery q;
    for (auto it = params.constBegin(); it != params.constEnd(); ++it)
        q.addQueryItem(it.key(), it.value());
    q.addQueryItem("api_sig", sig);
    q.addQueryItem("format", "json");
    url.setQuery(q);

    QNetworkReply *reply = m_net.get(QNetworkRequest(url));
    connect(reply, &QNetworkReply::finished, this, [this, reply]{
        reply->deleteLater();
        QJsonObject session = QJsonDocument::fromJson(reply->readAll())
                                  .object().value("session").toObject();
        QString key  = session.value("key").toString();
        QString name = session.value("name").toString();
        if (key.isEmpty()) {
            emit authenticationFailed("Authorization failed — did you approve the app in the browser?");
            return;
        }

        m_sessionKey = key;
        m_username   = name;
        m_pendingToken.clear();

        QSettings s("MusicPlayer", "musicplayer");
        s.setValue("lastfm/sessionKey", m_sessionKey);
        s.setValue("lastfm/username",   m_username);

        emit authenticationSucceeded(m_username);
        flushQueue();
    });
}

void LastfmScrobbler::signOut()
{
    m_sessionKey.clear();
    m_username.clear();
    m_pendingToken.clear();

    // Anything queued was signed with a session key that's about to be
    // invalid too, so drop the in-flight scrobble timer rather than let it
    // fire against a cleared session.
    m_scrobbleTimer.stop();
    m_scrobblePending = false;

    QSettings s("MusicPlayer", "musicplayer");
    s.remove("lastfm/sessionKey");
    s.remove("lastfm/username");

    emit signedOut();
}

// ---------------------------------------------------------------------------
// Playback hooks
// ---------------------------------------------------------------------------
void LastfmScrobbler::trackStarted(const PlaylistEntry &entry)
{
    // Whatever was pending for the previous track didn't play long enough.
    m_scrobbleTimer.stop();
    m_scrobblePending = false;

    if (!m_enabled || m_sessionKey.isEmpty()) return;
    if (entry.durationMs < 30000) return;   // Last.fm's own minimum

    TitleFormatTrack t = TitleFormatTrack::fromEntry(entry);

    if (!m_skipFormat.isEmpty() && !TitleFormatter::evaluate(m_skipFormat, t).isEmpty())
        return;   // Skip format evaluated truthy

    QString artist      = TitleFormatter::evaluate(m_artistFormat, t);
    QString albumArtist = TitleFormatter::evaluate(m_albumArtistFormat, t);
    QString album       = TitleFormatter::evaluate(m_albumFormat, t);
    QString title       = TitleFormatter::evaluate(m_titleFormat, t);

    if (artist.isEmpty() || title.isEmpty()) return;   // Last.fm requires both

    if (m_nowPlayingEnabled)
        sendNowPlaying(artist, title, album, albumArtist);

    m_pendingArtist         = artist;
    m_pendingTrack          = title;
    m_pendingAlbum          = album;
    m_pendingAlbumArtist    = albumArtist;
    m_pendingTrackStartUnix = QDateTime::currentSecsSinceEpoch();

    qint64 thresholdMs = qMin<qint64>(entry.durationMs / 2, 4 * 60 * 1000);
    m_scrobblePending = true;
    m_scrobbleTimer.start(thresholdMs);
}

void LastfmScrobbler::playbackPaused()
{
    if (!m_scrobblePending || !m_scrobbleTimer.isActive()) return;
    m_scrobbleRemainingMs = m_scrobbleTimer.remainingTime();
    m_scrobbleTimer.stop();
}

void LastfmScrobbler::playbackResumed()
{
    if (!m_scrobblePending || m_scrobbleTimer.isActive()) return;
    if (m_scrobbleRemainingMs > 0)
        m_scrobbleTimer.start(m_scrobbleRemainingMs);
}

// ---------------------------------------------------------------------------
// Network calls
// ---------------------------------------------------------------------------
void LastfmScrobbler::sendNowPlaying(const QString &artist, const QString &track,
                                     const QString &album, const QString &albumArtist)
{
    QMap<QString,QString> params;
    params["method"]  = "track.updateNowPlaying";
    params["api_key"] = m_apiKey;
    params["sk"]      = m_sessionKey;
    params["artist"]  = artist;
    params["track"]   = track;
    if (!album.isEmpty())       params["album"] = album;
    if (!albumArtist.isEmpty()) params["albumArtist"] = albumArtist;
    QString sig = sign(params);

    QUrlQuery body;
    for (auto it = params.constBegin(); it != params.constEnd(); ++it)
        body.addQueryItem(it.key(), it.value());
    body.addQueryItem("api_sig", sig);
    body.addQueryItem("format", "json");

    QNetworkRequest req((QUrl(kApiUrl)));
    req.setHeader(QNetworkRequest::ContentTypeHeader, "application/x-www-form-urlencoded");
    QNetworkReply *reply = m_net.post(req, body.toString(QUrl::FullyEncoded).toUtf8());
    connect(reply, &QNetworkReply::finished, reply, &QNetworkReply::deleteLater);   // fire-and-forget
}

void LastfmScrobbler::doScrobble(const QString &artist, const QString &track, const QString &album,
                                 const QString &albumArtist, qint64 timestamp)
{
    if (m_sessionKey.isEmpty()) return;

    QMap<QString,QString> params;
    params["method"]    = "track.scrobble";
    params["api_key"]   = m_apiKey;
    params["sk"]        = m_sessionKey;
    params["artist"]    = artist;
    params["track"]     = track;
    params["timestamp"] = QString::number(timestamp);
    if (!album.isEmpty())       params["album"] = album;
    if (!albumArtist.isEmpty()) params["albumArtist"] = albumArtist;
    QString sig = sign(params);

    QUrlQuery body;
    for (auto it = params.constBegin(); it != params.constEnd(); ++it)
        body.addQueryItem(it.key(), it.value());
    body.addQueryItem("api_sig", sig);
    body.addQueryItem("format", "json");

    QNetworkRequest req((QUrl(kApiUrl)));
    req.setHeader(QNetworkRequest::ContentTypeHeader, "application/x-www-form-urlencoded");
    QNetworkReply *reply = m_net.post(req, body.toString(QUrl::FullyEncoded).toUtf8());

    connect(reply, &QNetworkReply::finished, this, [this, reply, artist, track, album, albumArtist, timestamp]{
        reply->deleteLater();
        if (reply->error() != QNetworkReply::NoError) {
            // Offline / Last.fm down — queue it. Last.fm accepts backdated
            // scrobbles, so nothing is lost.
            Database::QueuedScrobble qs;
            qs.artist = artist; qs.track = track; qs.album = album;
            qs.albumArtist = albumArtist; qs.timestamp = timestamp;
            m_db->enqueueScrobble(qs);
            return;
        }
        flushQueue();   // network's working again — clear anything queued from earlier
    });
}

void LastfmScrobbler::flushQueue()
{
    if (m_sessionKey.isEmpty()) return;

    for (const auto &qs : m_db->pendingScrobbles()) {
        QMap<QString,QString> params;
        params["method"]    = "track.scrobble";
        params["api_key"]   = m_apiKey;
        params["sk"]        = m_sessionKey;
        params["artist"]    = qs.artist;
        params["track"]     = qs.track;
        params["timestamp"] = QString::number(qs.timestamp);
        if (!qs.album.isEmpty())       params["album"] = qs.album;
        if (!qs.albumArtist.isEmpty()) params["albumArtist"] = qs.albumArtist;
        QString sig = sign(params);

        QUrlQuery body;
        for (auto it = params.constBegin(); it != params.constEnd(); ++it)
            body.addQueryItem(it.key(), it.value());
        body.addQueryItem("api_sig", sig);
        body.addQueryItem("format", "json");

        QNetworkRequest req((QUrl(kApiUrl)));
        req.setHeader(QNetworkRequest::ContentTypeHeader, "application/x-www-form-urlencoded");
        QNetworkReply *reply = m_net.post(req, body.toString(QUrl::FullyEncoded).toUtf8());

        int id = qs.id;
        connect(reply, &QNetworkReply::finished, this, [this, reply, id]{
            reply->deleteLater();
            if (reply->error() == QNetworkReply::NoError)
                m_db->removeQueuedScrobble(id);
        });
    }
}
