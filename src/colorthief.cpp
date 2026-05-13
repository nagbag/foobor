#include "colorthief.h"

static QVector<QColor> runThief(const QImage &image, int colorCount, int quality)
{
    QImage rgba = image.convertToFormat(QImage::Format_RGBA8888);
    uint8_t *data = const_cast<uint8_t*>(rgba.constBits());

    auto colors = get_palette_cpp(data, rgba.width(), rgba.height(), colorCount, quality);

    QVector<QColor> result;
    result.reserve(static_cast<int>(colors.size()));
    for (const auto &c : colors)
        result.append(QColor(c[0], c[1], c[2]));
    return result;
}

QColor ColorThief::dominantColor(const QImage &image, int quality) {
    auto p = runThief(image, 1, quality);
    return p.isEmpty() ? QColor(0,0,0) : p.first();
}

QVector<QColor> ColorThief::palette(const QImage &image, int colorCount, int quality) {
    return runThief(image, colorCount, quality);
}
