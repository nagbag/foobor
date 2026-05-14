#include "tagLoader.h"

#include <taglib/fileref.h>
#include <taglib/tpropertymap.h>

TagLoader::TagLoader(QObject *parent) : QObject(parent) {}

void TagLoader::load(const QStringList &filePaths)
{
    for (int i = 0; i < filePaths.size(); ++i) {
        TagLib::FileRef ref(filePaths[i].toUtf8().constData());
        if (ref.isNull() || !ref.file()) continue;

        TagLib::PropertyMap props = ref.file()->properties();
        QHash<QString, QString> tags;
        for (auto it = props.begin(); it != props.end(); ++it) {
            if (it->second.isEmpty()) continue;
            QString key = QString::fromStdString(it->first.to8Bit(true)).toLower();
            QString val = QString::fromStdString(it->second.front().to8Bit(true));
            tags.insert(key, val);
        }
        emit tagsLoaded(i, tags);
    }
    emit finished();
}
