#pragma once
#include <QObject>
#include <QStringList>

struct LyricWord {
    qint64  ms;
    QString text;
};

struct LyricLine {
    qint64  ms;
    QString text;
    QList<LyricWord> words;   // non-empty only for eLRC lines
    qint64  endMs;            // line-end timestamp, -1 if the file doesn't give one
};

class LyricsLoader : public QObject
{
    Q_OBJECT
public:
    explicit LyricsLoader(QObject *parent = nullptr);

public slots:
    void load(const QString &filePath);

signals:
    void syncedLyricsReady(QList<LyricLine> lines);
    void unsyncedLyricsReady(QString text);
    void noLyricsFound();
    void instrumentalFound();

private:
    static QString       readLrcFile(const QString &filePath);
    static QString       readTagLyrics(const QString &filePath);
    static bool          isSynced(const QString &text);
    static bool          isInstrumental(const QString &text);
    static QList<LyricLine> parseLrc(const QString &text);
};
