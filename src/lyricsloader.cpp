#include "lyricsloader.h"

#include <QFileInfo>
#include <QFile>
#include <QTextStream>
#include <QRegularExpression>
#include <QDir>
#include <QDebug>

#include <taglib/fileref.h>
#include <taglib/tpropertymap.h>

LyricsLoader::LyricsLoader(QObject *parent) : QObject(parent) {
    qRegisterMetaType<QList<LyricLine>>("QList<LyricLine>");
}

// ---------------------------------------------------------------------------
void LyricsLoader::load(const QString &filePath)
{
    // 1. Try .lrc file first
    QString lrc = readLrcFile(filePath);
    if (!lrc.isEmpty() && isSynced(lrc)) {
        emit syncedLyricsReady(parseLrc(lrc));
        return;
    }

    // 2. Try tag lyrics
    QString tagText = readTagLyrics(filePath);

    // .lrc content without timestamps counts as unsynced plain text too
    QString plainCandidate = !lrc.isEmpty() ? lrc : tagText;

    if (!tagText.isEmpty()) {
        if (isSynced(tagText)) {
            emit syncedLyricsReady(parseLrc(tagText));
            return;
        }
        emit unsyncedLyricsReady(tagText);
        return;
    }

    if (!lrc.isEmpty()) {
        // lrc file existed but had no timestamps
        emit unsyncedLyricsReady(lrc);
        return;
    }

    emit noLyricsFound();
}

// ---------------------------------------------------------------------------
QString LyricsLoader::readLrcFile(const QString &filePath)
{
    QFileInfo fi(filePath);
    QString lrcPath = fi.dir().filePath(fi.completeBaseName() + ".lrc");
    QFile f(lrcPath);
    fprintf(stderr, "Looking for LRC at: %s\n", lrcPath.toUtf8().constData());
    fflush(stderr);
    if (!f.open(QIODevice::ReadOnly | QIODevice::Text))
        return {};
    QTextStream in(&f);
    in.setCodec("UTF-8");
    return in.readAll();
}


// ---------------------------------------------------------------------------
QString LyricsLoader::readTagLyrics(const QString &filePath)
{
    TagLib::FileRef ref(filePath.toUtf8().constData());
    if (ref.isNull() || !ref.file()) return {};

    TagLib::PropertyMap props = ref.file()->properties();

    // DEBUG: print all available keys
    /*
    for (auto it = props.begin(); it != props.end(); ++it) {
        fprintf(stderr, "TAG KEY: [%s]\n", it->first.to8Bit(true).c_str());
    }
    fflush(stderr);
    */

    // Keys to check in priority order — deliberately exclude UNSYNCEDLYRICS
    // because the tag name is unreliable; we detect sync from content instead.
    static const std::vector<std::string> keys = {
        "LYRICS", "UNSYNCEDLYRICS", "SYNCEDLYRICS", "COMMENT"
    };

    for (const auto &key : keys) {
        auto it = props.find(key);
        if (it == props.end() || it->second.isEmpty()) continue;
        QString text = QString::fromStdString(it->second.front().to8Bit(true)).trimmed();
        //fprintf(stderr, "text: %s\n", qPrintable(text)); // debug
        if (!text.isEmpty())
            return text;
    }
    return {};
}

// ---------------------------------------------------------------------------
// A file is considered synced if it contains at least one LRC timestamp tag.
bool LyricsLoader::isSynced(const QString &text)
{
    static const QRegularExpression kTimestamp(R"(\[\d{1,3}:\d{2}[.:]\d{2,3}\])");
    return kTimestamp.match(text).hasMatch();
}

// ---------------------------------------------------------------------------
// Parse LRC format into a list of (ms, text) pairs, sorted by time.
// Handles:
//   [mm:ss.xx]  (centiseconds)
//   [mm:ss.xxx] (milliseconds)
//   [mm:ss:xx]  (alternative separator)
//   Multiple timestamps on one line: [00:01.00][00:02.00]Line text
//   Metadata tags like [ar:Artist] are silently skipped.
QList<LyricLine> LyricsLoader::parseLrc(const QString &text)
{
    static const QRegularExpression kTagLine(
        R"(^\s*(\[(?:[a-zA-Z]+:.*?)\]\s*)+$)");   // metadata-only line
    static const QRegularExpression kTimestamp(
        R"(\[(\d{1,3}):(\d{2})[.:](\d{2,3})\])");

    QList<LyricLine> lines;

    for (const QString &raw : text.split('\n')) {
        QString line = raw.trimmed();
        if (line.isEmpty()) continue;
        // Skip pure metadata lines
        if (kTagLine.match(line).hasMatch()) continue;

        QRegularExpressionMatchIterator it = kTimestamp.globalMatch(line);
        // Collect all timestamps on this line
        QList<qint64> timestamps;
        int lastMatchEnd = 0;
        while (it.hasNext()) {
            QRegularExpressionMatch m = it.next();
            qint64 mins  = m.captured(1).toLongLong();
            qint64 secs  = m.captured(2).toLongLong();
            QString frac = m.captured(3);
            // Normalise fraction to milliseconds
            qint64 ms = (frac.length() <= 2)
                            ? frac.toLongLong() * 10   // centiseconds
                            : frac.toLongLong();        // already ms
            timestamps << (mins * 60000 + secs * 1000 + ms);
            lastMatchEnd = m.capturedEnd();
        }
        if (timestamps.isEmpty()) continue;

        QString lyricText = line.mid(lastMatchEnd).trimmed();
        // Blank instrumental lines are kept so scrolling stays accurate
        for (qint64 ts : timestamps) {
            lines << LyricLine{ ts, lyricText };
        }
    }

    std::sort(lines.begin(), lines.end(),
              [](const LyricLine &a, const LyricLine &b){ return a.ms < b.ms; });
    return lines;
}
