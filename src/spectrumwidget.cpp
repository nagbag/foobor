#include "spectrumwidget.h"
#include <QPainter>
#include <QLinearGradient>
#include <algorithm>

SpectrumWidget::SpectrumWidget(QWidget *parent)
    : QWidget(parent)
    , m_left(BAND_COUNT, 0.0f),      m_right(BAND_COUNT, 0.0f)
    , m_peakLeft(BAND_COUNT, 0.0f),  m_peakRight(BAND_COUNT, 0.0f)
    , m_targetLeft(BAND_COUNT, 0.0f), m_targetRight(BAND_COUNT, 0.0f)
{
    setAttribute(Qt::WA_TranslucentBackground);
    setStyleSheet("background: transparent;");

    connect(&m_decayTimer, &QTimer::timeout, this, &SpectrumWidget::decay);
    m_decayTimer.start(1000 / FRAME_RATE);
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
    for (int i = 0; i < BAND_COUNT; ++i) {
        m_targetRight[i] = right[i];
        if (left[i]  > m_peakLeft[i])  m_peakLeft[i]  = left[i];
        if (right[i] > m_peakRight[i]) m_peakRight[i] = right[i];
    }
}
void SpectrumWidget::decay()
{
    bool changed = false;
    for (int i = 0; i < BAND_COUNT; ++i) {
        // Lerp displayed value toward target each frame
        float newL = m_left[i]  + (m_targetLeft[i]  - m_left[i])  * BAR_LERP_SPEED;
        float newR = m_right[i] + (m_targetRight[i] - m_right[i]) * BAR_LERP_SPEED;

        // Also decay the target itself slowly
        m_targetLeft[i]  = std::max(0.0f, m_targetLeft[i]  - TARGET_DECAY_RATE);
        m_targetRight[i] = std::max(0.0f, m_targetRight[i] - TARGET_DECAY_RATE);

        if (m_peakLeft[i]  > 0.0f) m_peakLeft[i]  = std::max(0.0f, m_peakLeft[i]  - PEAK_DECAY_RATE);
        if (m_peakRight[i] > 0.0f) m_peakRight[i] = std::max(0.0f, m_peakRight[i] - PEAK_DECAY_RATE);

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
    const int gap    = BAR_GAP_PX;
    const float barW = static_cast<float>(halfW - (BAND_COUNT - 1) * gap) / BAND_COUNT;
    if (barW < 1.0f) return;

    // Gradient: bottom (bright) → top (dim)
    QLinearGradient grad(0, H, 0, 0);
    grad.setColorAt(0.0,                m_barColor);
    grad.setColorAt(GRADIENT_MID_POINT, m_barColor.lighter(GRADIENT_MID_LIGHTER));
    grad.setColorAt(1.0,                m_barColor.lighter(GRADIENT_TOP_LIGHTER));
    QBrush barBrush(grad);

    auto drawSide = [&](const QVector<float> &mags, const QVector<float> &peaks,
                        bool mirrorX)
    {
        for (int i = 0; i < BAND_COUNT; ++i) {
            // Band index: left channel draws highest freq at centre,
            // right channel draws lowest freq at centre — mirror effect
            int band = mirrorX ? (BAND_COUNT - 1 - i) : i;

            float mag  = mags[band];
            float peak = peaks[band];

            // X position within this half
            float x = i * (barW + gap);
            if (mirrorX)
                x = halfW + i * (barW + gap);   // right half starts at centre

            int barH  = static_cast<int>(mag  * H);
            int peakY = H - static_cast<int>(peak * H) - PEAK_DOT_OFFSET_PX;

            if (barH > 0) {
                p.fillRect(QRectF(x, H - barH, barW, barH), barBrush);
            }

            // Peak dot
            if (m_showPeaks && peak > PEAK_DOT_MIN_MAG) {
                p.fillRect(QRectF(x, peakY, barW, PEAK_DOT_HEIGHT_PX), m_peakColor);
            }
        }
    };

    // Left channel: band 0 (bass) on the far left, band 127 at centre
    drawSide(m_left,  m_peakLeft,  false);
    // Right channel: band 0 (bass) at centre, band 127 on far right  (mirrored)
    drawSide(m_right, m_peakRight, true);
}
