#include "palettegenerator.h"
#include "FastColorThief.h"   // your existing ColorThief::palette

#include <cmath>
#include <QDebug>

// ---------- Helper structures & functions (file‑private) ----------

struct SwatchTarget {
    QString name;
    float minSat, maxSat;
    float minLight, maxLight;
};

static const SwatchTarget targets[] = {
    { "Vibrant",      0.7f, 1.0f, 0.40f, 0.70f },
    { "LightVibrant", 0.7f, 1.0f, 0.70f, 1.00f },
    { "DarkVibrant",  0.7f, 1.0f, 0.10f, 0.35f },
    { "Muted",        0.0f, 0.3f, 0.40f, 0.70f },
    { "LightMuted",   0.0f, 0.3f, 0.70f, 1.00f },
    { "DarkMuted",    0.0f, 0.3f, 0.10f, 0.35f },
    };

// Score a colour for a given target saturation/lightness, with penalties
// for falling outside the allowed ranges.
static double scoreForTarget(const QColor &c, const SwatchTarget &t)
{
    float s = c.saturationF();
    float l = c.lightnessF();

    double satPen = (s < t.minSat) ? (t.minSat - s) * 2.0 :
                        (s > t.maxSat) ? (s - t.maxSat) * 2.0 : 0.0;
    double lightPen = (l < t.minLight) ? (t.minLight - l) * 3.0 :
                          (l > t.maxLight) ? (l - t.maxLight) * 3.0 : 0.0;

    double satScore   = -std::abs(s - (t.minSat + t.maxSat) / 2.0);
    double lightScore = -std::abs(l - (t.minLight + t.maxLight) / 2.0);

    return satScore + lightScore - satPen - lightPen;
}

// -----------------------------------------------------------------
// Public API
// -----------------------------------------------------------------

QHash<QString, QColor> PaletteGenerator::generateSwatches(const QImage &image,
                                                          int paletteSize)
{
    // 1. Get the dominant colours from ColorThief
    QImage rgba = image.convertToFormat(QImage::Format_RGBA8888);
    auto colors = get_palette_cpp(const_cast<uint8_t*>(rgba.constBits()), rgba.width(), rgba.height(), paletteSize, 10);

    // Discard palette entries with no actual pixels — these are quantization
    // artifacts from ColorThief splitting empty regions of colour space.
    QVector<QColor> palette;
    for (const auto &[c, count] : colors) {
        if (count > 0)
            palette.append(QColor(c[0], c[1], c[2]));
    }

    // DEBUG
    /*
    for (const auto &[c, count] : colors) {
        QColor qc(c[0], c[1], c[2]);
        qDebug() << qc.name() << "sat:" << qc.saturationF() << "light:" << qc.lightnessF() << "count:" << count;
    }
    */

    if (palette.isEmpty()) {
        // Fallback: return a neutral grey palette
        QHash<QString, QColor> fallback;
        for (const SwatchTarget &t : targets)
            fallback[t.name] = QColor::fromHslF(0.0f, t.minSat,
                                                (t.minLight + t.maxLight) / 2.0f);
        return fallback;
    }

    // 2. Build a swatch map
    QHash<QString, QColor> swatchMap;

    for (const SwatchTarget &t : targets) {
        QColor best;
        double bestScore = -1e9;

        for (const QColor &c : palette) {
            double score = scoreForTarget(c, t);
            if (score > bestScore) {
                bestScore = score;
                best = c;
            }
        }

        if (best.isValid()) {
            // 3. Nudge lightness if the best match is too far off
            float targetLight = (t.minLight + t.maxLight) / 2.0f;
            float h, s, l;   // Qt6: QColor::getHslF() takes float*
            best.getHslF(&h, &s, &l);
            float diff = std::abs(l - targetLight);
            if (diff > 0.15f) {
                l = qBound(0.0f, l + (targetLight - l) * 0.6f, 1.0f);
                best.setHslF(h, s, l);
            }
        } else {
            // No colour qualified – create a neutral grey at the target lightness
            best = QColor::fromHslF(0.0f, t.minSat,
                                    (t.minLight + t.maxLight) / 2.0f);
        }

        swatchMap[t.name] = best;
    }

    return swatchMap;
}
