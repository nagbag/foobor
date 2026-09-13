#pragma once
#include <QObject>
#include <QNetworkAccessManager>
#include <QTimer>
#include "playlistWidget.h"   // PlaylistEntry
#include "database.h"

class LastfmScrobbler : public QObject
{
    Q_OBJECT
public:
    explicit LastfmScrobbler(Database *db, QObject *parent = nullptr);

    void loadSettings();   // re-reads enabled/session/format-string QSettings keys
    bool isAuthenticated() const { return !m_sessionKey.isEmpty(); }
    QString authenticatedUser() const { return m_username; }

public slots:
    // Called by MainWindow at the exact points it already resolves this data —
    // see onTrackChanged() and the playingChanged lambda in setupUi().
    void trackStarted(const PlaylistEntry &entry);
    void playbackPaused();
    void playbackResumed();

    // Auth flow, called from the Settings → Playback page
    void requestAuthorization();   // gets a request token, opens the browser to authorize it
    void confirmAuthorization();   // call after the user has authorized in the browser
    void signOut();

    void setCredentials(const QString &apiKey, const QString &apiSecret) {
        m_apiKey = apiKey;
        m_apiSecret = apiSecret;
    }

signals:
    void authenticationSucceeded(const QString &username);
    void authenticationFailed(const QString &error);
    void signedOut();

private:
    QString sign(QMap<QString,QString> params) const;
    void sendNowPlaying(const QString &artist, const QString &track,
                        const QString &album, const QString &albumArtist);
    void doScrobble(const QString &artist, const QString &track, const QString &album,
                    const QString &albumArtist, qint64 timestamp);
    void flushQueue();

    Database *m_db;
    QNetworkAccessManager m_net;

    QString m_apiKey;
    QString m_apiSecret;

    QString m_sessionKey;
    QString m_username;
    QString m_pendingToken;   // set by requestAuthorization(), consumed by confirmAuthorization()

    bool m_enabled = false;
    bool m_nowPlayingEnabled = true;

    QString m_artistFormat, m_albumArtistFormat, m_albumFormat, m_titleFormat,
            m_mbidFormat, m_skipFormat;

    // Scrobble-eligibility timer: scheduled for min(duration/2, 4min) at
    // trackStarted(), cancelled outright if the track changes before it
    // fires, paused/resumed across playbackPaused()/Resumed() so time spent
    // paused doesn't count toward the threshold.
    QTimer  m_scrobbleTimer;
    qint64  m_scrobbleRemainingMs = 0;
    bool    m_scrobblePending = false;
    qint64  m_pendingTrackStartUnix = 0;
    QString m_pendingArtist, m_pendingTrack, m_pendingAlbum, m_pendingAlbumArtist;
};
