#pragma once
#include <QColor>
#include <QImage>
#include <QVector>
#include "FastColorThief.h"

class ColorThief {
public:
    static QColor dominantColor(const QImage &image, int quality = 10);
    static QVector<QColor> palette(const QImage &image, int colorCount = 5, int quality = 10);
};
