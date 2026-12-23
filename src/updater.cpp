#include "updater.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QDesktopServices>
#include <QDir>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMessageBox>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QProcess>
#include <QProgressDialog>
#include <QPushButton>
#include <QSettings>
#include <QStandardPaths>
#include <QSysInfo>
#include <QUrl>

#include <cerrno>
#include <cstdio>
#include <cstring>

#ifndef FOOBOR_VERSION
#define FOOBOR_VERSION "0.0"
#endif

static const char *kRepo = "nagbag/foobor";

#ifdef Q_OS_MACOS
// Runs after Foobor has quit: swaps the .app, reopens it. On any failure the
// old app is put back and reopened, so a bad update never leaves you without one.
static const char *kMacApplyScript = R"SH(#!/bin/sh
PID="$1"; ZIP="$2"; APP="$3"
LOG="$HOME/Library/Logs/Foobor-update.log"
mkdir -p "$HOME/Library/Logs"
exec >>"$LOG" 2>&1
echo "== $(date): $ZIP -> $APP"
[ -n "$APP" ] && [ -d "$APP" ] || { echo "bad app path"; exit 1; }
fail() {
    echo "FAILED: $1"
    /usr/bin/open "$APP"
    /usr/bin/osascript -e 'display dialog "Foobor could not be updated. Details: ~/Library/Logs/Foobor-update.log" buttons {"OK"} default button 1' >/dev/null 2>&1
    exit 1
}
WORK="$(mktemp -d /tmp/foobor-update.XXXXXX)" || fail "mktemp"
i=0
while kill -0 "$PID" 2>/dev/null && [ "$i" -lt 150 ]; do sleep 0.2; i=$((i+1)); done
/usr/bin/ditto -x -k "$ZIP" "$WORK" || fail "unzip"
NEW="$WORK/$(basename "$APP")"
[ -d "$NEW" ] || fail "no app inside zip"
/usr/bin/xattr -dr com.apple.quarantine "$NEW" 2>/dev/null
OLD="$APP.old"
rm -rf "$OLD"
mv "$APP" "$OLD" || fail "cannot move the old app (permissions?)"
if ! mv "$NEW" "$APP"; then
    mv "$OLD" "$APP"
    fail "cannot move the new app into place"
fi
rm -rf "$OLD" "$WORK" "$ZIP"
echo "ok"
/usr/bin/open "$APP"
)SH";
#endif

// ---------------------------------------------------------------------------
Updater::Updater(QWidget *dialogParent)
    : QObject(dialogParent)
    , m_parent(dialogParent)
    , m_nam(new QNetworkAccessManager(this))
{
    if (!m_parent) return;

    // Built-in UI: once a download is complete, install it and quit.
    connect(this, &Updater::downloadFinished, this, [this](const QString &path) {
        QString err;
        if (install(path, &err)) {
            qApp->quit();
        } else {
            QMessageBox::warning(m_parent, "Update failed",
                "The update was downloaded but could not be installed:\n" + err +
                "\n\nYou can install it manually from:\n" + m_dlInfo.pageUrl);
        }
    });
    connect(this, &Updater::downloadFailed, this, [this](const QString &msg) {
        if (msg == "cancelled") return;
        QMessageBox::warning(m_parent, "Update failed", "Download failed:\n" + msg);
    });
}

QString Updater::currentVersion() { return QString::fromLatin1(FOOBOR_VERSION); }
QString Updater::repo()           { return QString::fromLatin1(kRepo); }

QString Updater::apiUrl()
{
    const QByteArray override = qgetenv("FOOBOR_UPDATE_API");   // testing only
    if (!override.isEmpty()) return QString::fromUtf8(override);
    return QString("https://api.github.com/repos/%1/releases?per_page=20").arg(repo());
}

QString Updater::thisPlatform()
{
#if defined(Q_OS_MACOS)
    return "macos";
#elif defined(Q_OS_LINUX)
    return "linux";
#else
    return "other";
#endif
}

#ifdef Q_OS_MACOS
static QString macAppBundlePath()
{
    QDir d(QCoreApplication::applicationDirPath());   // Foobor.app/Contents/MacOS
    if (d.cdUp() && d.cdUp() && d.absolutePath().endsWith(".app"))
        return d.absolutePath();
    return {};
}
#endif

bool Updater::canSelfInstall()
{
#if defined(Q_OS_MACOS)
    const QString app = macAppBundlePath();
    return !app.isEmpty() && QFileInfo(QFileInfo(app).absolutePath()).isWritable();
#elif defined(Q_OS_LINUX)
    const QString ai = QString::fromLocal8Bit(qgetenv("APPIMAGE"));
    return !ai.isEmpty() && QFileInfo::exists(ai) && QFileInfo(QFileInfo(ai).absolutePath()).isWritable();
#else
    return false;
#endif
}

// ---------------------------------------------------------------------------
UpdateInfo Updater::pickRelease(const QByteArray &json, const QVersionNumber &current,
                                bool includePrereleases, const QString &platform,
                                const QString &cpuArch)
{
    UpdateInfo best;
    QVersionNumber bestV = current;

    const QJsonArray releases = QJsonDocument::fromJson(json).array();
    for (const QJsonValue &rv : releases) {
        const QJsonObject r = rv.toObject();
        if (r["draft"].toBool()) continue;
        if (r["prerelease"].toBool() && !includePrereleases) continue;

        const QString tag = r["tag_name"].toString();
        QString vs = tag;
        if (vs.startsWith('v') || vs.startsWith('V')) vs.remove(0, 1);
        const QVersionNumber v = QVersionNumber::fromString(vs);
        if (v.isNull() || v <= bestV) continue;

        const QJsonArray assets = r["assets"].toArray();
        for (const QJsonValue &av : assets) {
            const QJsonObject a = av.toObject();
            const QString name = a["name"].toString();

            bool match = false;
            if (platform == "macos")
                match = name.endsWith("-macOS.zip", Qt::CaseInsensitive);
            else if (platform == "linux")
                match = name.endsWith(".AppImage", Qt::CaseInsensitive)
                        && (cpuArch.isEmpty() || name.contains(cpuArch, Qt::CaseInsensitive));
            if (!match) continue;

            bestV = v;
            best.version   = v.toString();
            best.tag       = tag;
            best.notes     = r["body"].toString();
            best.pageUrl   = r["html_url"].toString();
            best.assetName = name;
            best.assetUrl  = a["browser_download_url"].toString();
            best.size      = static_cast<qint64>(a["size"].toDouble());
            QString digest = a["digest"].toString();            // "sha256:<hex>"
            best.sha256    = digest.startsWith("sha256:") ? digest.mid(7).toLower() : QString();
            break;
        }
    }
    return best;
}

// ---------------------------------------------------------------------------
static QNetworkRequest makeRequest(const QUrl &url, const char *accept)
{
    QNetworkRequest req(url);
    req.setHeader(QNetworkRequest::UserAgentHeader, "Foobor/" FOOBOR_VERSION);
    req.setRawHeader("Accept", accept);
    req.setAttribute(QNetworkRequest::RedirectPolicyAttribute,
                     QNetworkRequest::NoLessSafeRedirectPolicy);
    req.setTransferTimeout(20000);
    return req;
}

void Updater::checkForUpdates(bool userInitiated)
{
    QSettings s("MusicPlayer", "musicplayer");
    if (!userInitiated) {
        if (!s.value("update/checkOnStartup", true).toBool()) return;
        const QDateTime last = s.value("update/lastCheck").toDateTime();
        if (last.isValid() && last.secsTo(QDateTime::currentDateTime()) < 12 * 3600) return;
    }
    if (m_reply) return;   // a check is already running

    m_userInitiated = userInitiated;
    QNetworkRequest req = makeRequest(QUrl(apiUrl()), "application/vnd.github+json");
    req.setRawHeader("X-GitHub-Api-Version", "2022-11-28");
    m_reply = m_nam->get(req);
    connect(m_reply, &QNetworkReply::finished, this, &Updater::onReleasesReply);
}

void Updater::onReleasesReply()
{
    QNetworkReply *reply = m_reply;
    m_reply = nullptr;
    reply->deleteLater();

    if (reply->error() != QNetworkReply::NoError) {
        QString msg = reply->errorString();
        const int http = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        if (http == 403 || http == 429) msg = "GitHub rate limit reached, try again later.";
        else if (http == 404) msg = "Release list not found (is the repository public?).";
        emit checkFailed(msg);
        if (m_userInitiated && m_parent)
            QMessageBox::warning(m_parent, "Check for Updates", "Could not check for updates:\n" + msg);
        return;
    }

    QSettings s("MusicPlayer", "musicplayer");
    s.setValue("update/lastCheck", QDateTime::currentDateTime());

    const UpdateInfo info = pickRelease(reply->readAll(),
                                        QVersionNumber::fromString(currentVersion()),
                                        s.value("update/includePrereleases", true).toBool(),
                                        thisPlatform(), QSysInfo::currentCpuArchitecture());
    if (info.valid()) {
        emit updateAvailable(info);
        if (m_parent) promptForUpdate(info);
    } else {
        emit upToDate();
        if (m_userInitiated && m_parent)
            QMessageBox::information(m_parent, "Check for Updates",
                                     "Foobor " + currentVersion() + " is up to date.");
    }
}

void Updater::promptForUpdate(const UpdateInfo &info)
{
    const bool selfInstall = canSelfInstall();

    QMessageBox box(m_parent);
    box.setIcon(QMessageBox::Information);
    box.setWindowTitle("Update available");
    box.setText(QString("Foobor %1 is available (you have %2).").arg(info.version, currentVersion()));
    box.setInformativeText(selfInstall
        ? "Foobor will download the update, restart, and keep your library and settings."
        : "This copy can't update itself, so the release page will open for a manual download.");
    if (!info.notes.trimmed().isEmpty())
        box.setDetailedText(info.notes.left(4000));
    QPushButton *go = box.addButton(selfInstall ? "Update and Restart" : "Open Release Page",
                                    QMessageBox::AcceptRole);
    box.addButton("Later", QMessageBox::RejectRole);
    box.exec();

    if (box.clickedButton() != go) return;
    if (selfInstall) download(info);
    else             QDesktopServices::openUrl(QUrl(info.pageUrl));
}

// ---------------------------------------------------------------------------
QString Updater::downloadTargetPath(const UpdateInfo &info) const
{
#ifdef Q_OS_LINUX
    const QByteArray ai = qgetenv("APPIMAGE");
    if (!ai.isEmpty())
        return QString::fromLocal8Bit(ai) + ".new";   // same filesystem -> atomic rename later
#endif
    return QStandardPaths::writableLocation(QStandardPaths::TempLocation)
           + "/foobor-update/" + info.assetName;
}

void Updater::download(const UpdateInfo &info)
{
    if (m_dlReply) return;
    m_dlInfo = info;

    const QString path = downloadTargetPath(info);
    QDir().mkpath(QFileInfo(path).absolutePath());
    m_dlFile.setFileName(path);
    if (!m_dlFile.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        emit downloadFailed("Cannot write " + path + ": " + m_dlFile.errorString());
        return;
    }
    m_cancelled = false;

    m_dlReply = m_nam->get(makeRequest(QUrl(info.assetUrl), "application/octet-stream"));
    connect(m_dlReply, &QNetworkReply::readyRead,        this, &Updater::onDownloadReadyRead);
    connect(m_dlReply, &QNetworkReply::downloadProgress, this, &Updater::downloadProgress);
    connect(m_dlReply, &QNetworkReply::finished,         this, &Updater::onDownloadFinished);

    if (m_parent) {
        m_progress = new QProgressDialog("Downloading Foobor " + info.version + "…",
                                         "Cancel", 0, 100, m_parent);
        m_progress->setWindowTitle("Updating Foobor");
        m_progress->setWindowModality(Qt::WindowModal);
        m_progress->setMinimumDuration(0);
        m_progress->setAutoClose(false);
        m_progress->setAutoReset(false);
        m_progress->setValue(0);
        connect(m_progress, &QProgressDialog::canceled, this, [this]{
            m_cancelled = true;
            if (m_dlReply) m_dlReply->abort();
        });
        connect(this, &Updater::downloadProgress, m_progress, [this](qint64 got, qint64 total){
            if (m_progress && total > 0) m_progress->setValue(int(got * 100 / total));
        });
    }
}

void Updater::onDownloadReadyRead()
{
    m_dlFile.write(m_dlReply->readAll());
}

void Updater::onDownloadFinished()
{
    QNetworkReply *reply = m_dlReply;
    m_dlReply = nullptr;
    reply->deleteLater();

    if (m_progress) {
        // close() would emit canceled() and make us treat a finished download as cancelled.
        m_progress->disconnect();
        m_progress->hide();
        m_progress->deleteLater();
        m_progress = nullptr;
    }

    const QString path = m_dlFile.fileName();
    m_dlFile.write(reply->readAll());          // anything left in the buffer
    m_dlFile.close();

    auto fail = [&](const QString &msg) {
        QFile::remove(path);
        emit downloadFailed(msg);
    };

    if (m_cancelled) return fail("cancelled");
    if (reply->error() != QNetworkReply::NoError)
        return fail(reply->errorString());

    const qint64 got = QFileInfo(path).size();
    if (m_dlInfo.size > 0 && got != m_dlInfo.size)
        return fail(QString("Incomplete download (%1 of %2 bytes).").arg(got).arg(m_dlInfo.size));

    if (!m_dlInfo.sha256.isEmpty()) {
        QFile f(path);
        QCryptographicHash h(QCryptographicHash::Sha256);
        if (!f.open(QIODevice::ReadOnly) || !h.addData(&f))
            return fail("Could not verify the download.");
        if (QString::fromLatin1(h.result().toHex()) != m_dlInfo.sha256)
            return fail("Checksum mismatch: the download is corrupt or has been tampered with.");
    }
    emit downloadFinished(path);
}

// ---------------------------------------------------------------------------
bool Updater::install(const QString &file, QString *error)
{
    auto setErr = [&](const QString &m) { if (error) *error = m; return false; };

#if defined(Q_OS_MACOS)
    const QString app = macAppBundlePath();
    if (app.isEmpty())
        return setErr("Foobor is not running from an .app bundle.");
    if (!QFileInfo(QFileInfo(app).absolutePath()).isWritable())
        return setErr("No permission to modify " + QFileInfo(app).absolutePath() + ".");

    const QString script = QFileInfo(file).absolutePath() + "/apply-update.sh";
    QFile sf(script);
    if (!sf.open(QIODevice::WriteOnly | QIODevice::Truncate))
        return setErr("Cannot write " + script);
    sf.write(kMacApplyScript);
    sf.close();
    QFile::setPermissions(script, QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner);

    if (!QProcess::startDetached("/bin/sh",
            { script, QString::number(QCoreApplication::applicationPid()), file, app }))
        return setErr("Could not start the update helper.");
    return true;

#elif defined(Q_OS_LINUX)
    const QByteArray ai = qgetenv("APPIMAGE");
    if (ai.isEmpty())
        return setErr("Foobor is not running as an AppImage.");

    QFile::setPermissions(file, QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner
                                | QFileDevice::ReadGroup | QFileDevice::ExeGroup
                                | QFileDevice::ReadOther | QFileDevice::ExeOther);
    // rename() over a running executable is safe on Linux: the old inode stays alive until we exit.
    if (::rename(file.toLocal8Bit().constData(), ai.constData()) != 0)
        return setErr(QString("Could not replace %1: %2").arg(QString::fromLocal8Bit(ai),
                                                              QString::fromLocal8Bit(std::strerror(errno))));

    // Relaunch once this process has exited.
    if (!QProcess::startDetached("/bin/sh",
            { "-c", "while kill -0 \"$0\" 2>/dev/null; do sleep 0.2; done; exec \"$1\"",
              QString::number(QCoreApplication::applicationPid()), QString::fromLocal8Bit(ai) }))
        return setErr("Updated, but could not relaunch. Please start Foobor again.");
    return true;

#else
    Q_UNUSED(file)
    return setErr("Automatic updates are not supported on this platform.");
#endif
}
