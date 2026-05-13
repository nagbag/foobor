#ifndef PALETTEGENERATOR_H
#define PALETTEGENERATOR_H

#include <QHash>
#include <QColor>
#include <QImage>

class PaletteGenerator
{
public:
    static QHash<QString, QColor> generateSwatches(const QImage &image,
                                                   int paletteSize = 12);
};

#endif // PALETTEGENERATOR_H
