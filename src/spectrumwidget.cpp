#include "spectrumwidget.h"
#include <QPainter>
#include <QLinearGradient>
#include <algorithm>

SpectrumWidget::SpectrumWidget(QWidget *parent)
    : QWidget(parent)
    , m_left(BANDS, 0.0f),      m_right(BANDS, 0.0f)
    , m_peakLeft(BANDS, 0.0f),  m_peakRight(BANDS, 0.0f)
    , m_targetLeft(BANDS, 0.0f), m_targetRight(BANDS, 0.0f)
{
    setAttribute(Qt::WA_TranslucentBackground);
    setStyleSheet("background: transparent;");

    connect(&m_decayTimer, &QTimer::timeout, this, &SpectrumWidget::decay);
    int frameRate = 165;
    m_decayTimer.start(1000 / frameRate);
}

void SpectrumWidget::setColors(const QColor &barColor, const QColor &peakColor)
{
    m_barColor  = barColor;
    m_peakColor = peakColor;
    update();
}

void SpectrumWidget::setShowPeaks(bool show)
{
    m_showPeaks = show;
    update();
}

void SpectrumWidget::onSpectrumReady(QVector<float> left, QVector<float> right)
{
    for (int i = 0; i < BANDS; ++i) {
        m_targetLeft[i]  = left[i];
        m_targetRight[i] = right[i];
        if (left[i]  > m_peakLeft[i])  m_peakLeft[i]  = left[i];
        if (right[i] > m_peakRight[i]) m_peakRight[i] = right[i];
    }
}
void SpectrumWidget::decay()
{
    bool changed = false;
    for (int i = 0; i < BANDS; ++i) {
        // Lerp displayed value toward target each frame
        float newL = m_left[i]  + (m_targetLeft[i]  - m_left[i])  * 0.15f;
        float newR = m_right[i] + (m_targetRight[i] - m_right[i]) * 0.15f;

        // Also decay the target itself slowly
        m_targetLeft[i]  = std::max(0.0f, m_targetLeft[i]  - 0.008f);
        m_targetRight[i] = std::max(0.0f, m_targetRight[i] - 0.008f);

        if (m_peakLeft[i]  > 0.0f) m_peakLeft[i]  = std::max(0.0f, m_peakLeft[i]  - PEAK_DECAY);
        if (m_peakRight[i] > 0.0f) m_peakRight[i] = std::max(0.0f, m_peakRight[i] - PEAK_DECAY);

        if (newL != m_left[i] || newR != m_right[i]) changed = true;
        m_left[i]  = newL;
        m_right[i] = newR;
    }
    if (changed) update();
}

void SpectrumWidget::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing, false);

    const int W = width();
    const int H = height();
    const int halfW = W / 2;

    // Each side has BANDS bars with 1px gap between them
    // barW = floor((halfW - (BANDS-1)*gap) / BANDS)
    const int gap    = 1;
    const float barW = static_cast<float>(halfW - (BANDS - 1) * gap) / BANDS;
    if (barW < 1.0f) return;

    // Gradient: bottom (bright) → top (dim)
    QLinearGradient grad(0, H, 0, 0);
    grad.setColorAt(0.0, m_barColor);
    grad.setColorAt(0.6, m_barColor.lighter(130));
    grad.setColorAt(1.0, m_barColor.lighter(180));
    QBrush barBrush(grad);

    auto drawSide = [&](const QVector<float> &mags, const QVector<float> &peaks,
                        bool mirrorX)
    {
        for (int i = 0; i < BANDS; ++i) {
            // Band index: left channel draws highest freq at centre,
            // right channel draws lowest freq at centre — mirror effect
            int band = mirrorX ? (BANDS - 1 - i) : i;

            float mag  = mags[band];
            float peak = peaks[band];

            // X position within this half
            float x = i * (barW + gap);
            if (mirrorX)
                x = halfW + i * (barW + gap);   // right half starts at centre

            int barH    = static_cast<int>(mag  * H);
            int peakY   = H - static_cast<int>(peak * H) - 2;

            if (barH > 0) {
                p.fillRect(QRectF(x, H - barH, barW, barH), barBrush);
            }

            // Peak dot
            if (m_showPeaks && peak > 0.01f) {
                p.fillRect(QRectF(x, peakY, barW, 2), m_peakColor);
            }
        }
    };

    // Left channel: band 0 (bass) on the far left, band 127 at centre
    drawSide(m_left,  m_peakLeft,  false);
    // Right channel: band 0 (bass) at centre, band 127 on far right  (mirrored)
    drawSide(m_right, m_peakRight, true);
}
