#pragma once
#include <QObject>
#include <QStringList>
#include <QHash>

class TagLoader : public QObject
{
    Q_OBJECT
public:
    explicit TagLoader(QObject *parent = nullptr);

public slots:
    void load(const QStringList &filePaths); // run on worker thread

signals:
    // Emitted in batches as files are processed
    void tagsLoaded(int index, QHash<QString,QString> tags);
    void finished();
};
