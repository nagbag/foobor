#pragma once

#include <QObject>
#include <QString>
#include <QVersionNumber>
#include <QFile>
#include <QCryptographicHash>
#include <memory>

class QNetworkAccessManager;
class QNetworkReply;
class QWidget;
class QProgressDialog;

// One downloadable release for *this* platform.
struct UpdateInfo
{
    QString version;     // "0.2"
    QString tag;         // "v0.2"
    QString notes;       // release body (markdown, shown as plain text)
    QString pageUrl;     // https://github.com/<repo>/releases/tag/v0.2
    QString assetName;   // Foobor-0.2-macOS.zip / Foobor-0.2-x86_64.AppImage
    QString assetUrl;    // browser_download_url
    QString sha256;      // lower-case hex, empty if GitHub gave no digest
    qint64  size = 0;
    bool valid() const { return !assetUrl.isEmpty(); }
};

// Checks GitHub Releases for a newer version, downloads it and swaps it in.
//
//   macOS : downloads  *-macOS.zip   -> a helper script replaces Foobor.app after we quit, then reopens it
//   Linux : downloads  *.AppImage    -> atomically replaces the running AppImage ($APPIMAGE), then relaunches
//
// With a dialogParent the class shows its own prompts/progress; with nullptr it
// is silent and only emits signals (used by the tests).
class Updater : public QObject
{
    Q_OBJECT
public:
    explicit Updater(QWidget *dialogParent = nullptr);

    static QString        currentVersion();
    static QString        repo();                 // "owner/name"
    static QString        apiUrl();               // overridable with $FOOBOR_UPDATE_API (testing)
    static bool           canSelfInstall();       // false -> we can only open the release page

    // Pure, testable: choose the newest release newer than `current` that has
    // an asset for `platform` ("macos" or "linux").
    static UpdateInfo     pickRelease(const QByteArray &releasesJson,
                                      const QVersionNumber &current,
                                      bool includePrereleases,
                                      const QString &platform,
                                      const QString &cpuArch);
    static QString        thisPlatform();

    // `userInitiated`: show "up to date"/error messages, ignore the once-per-12h throttle.
    void checkForUpdates(bool userInitiated);
    void download(const UpdateInfo &info);
    // Swap in the downloaded file; on success the caller must quit the app.
    bool install(const QString &downloadedFile, QString *error);

signals:
    void updateAvailable(const UpdateInfo &info);
    void upToDate();
    void checkFailed(const QString &message);
    void downloadProgress(qint64 received, qint64 total);
    void downloadFinished(const QString &path);
    void downloadFailed(const QString &message);

private slots:
    void onReleasesReply();
    void onDownloadReadyRead();
    void onDownloadFinished();

private:
    void promptForUpdate(const UpdateInfo &info);
    QString downloadTargetPath(const UpdateInfo &info) const;

    QWidget               *m_parent = nullptr;
    QNetworkAccessManager *m_nam    = nullptr;
    QNetworkReply         *m_reply  = nullptr;     // releases list
    QNetworkReply         *m_dlReply = nullptr;    // asset download
    QFile                  m_dlFile;
    UpdateInfo             m_dlInfo;
    bool                   m_userInitiated = false;
    bool                   m_cancelled     = false;
    QProgressDialog       *m_progress = nullptr;
};
