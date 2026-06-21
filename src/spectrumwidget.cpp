#include "spectrumwidget.h"
#include "GStPlayer.h"
#include <QPainter>
#include <QLinearGradient>
#include <QSettings>
#include <algorithm>
#include <QDateTime>
#include <QDebug>
#include <QMenu>
#include <QContextMenuEvent>
#include <QApplication>
#include <QWindow>

SpectrumWidget::SpectrumWidget(QWidget *parent)
    : QWidget(parent)
{
    setAttribute(Qt::WA_TranslucentBackground);
    setStyleSheet("background: transparent;");

    loadSettings();
    resizeBands(m_bandCount);

    connect(&m_decayTimer, &QTimer::timeout, this, &SpectrumWidget::decay);
    m_decayTimer.setInterval(1000 / m_frameRate);
    updateTimerState();
}

// ---------------------------------------------------------------------------
// Private helpers
// ---------------------------------------------------------------------------

void SpectrumWidget::resizeBands(int count)
{
    m_left.fill(0.0f, count);        m_right.fill(0.0f, count);
    m_peakLeft.fill(0.0f, count);    m_peakRight.fill(0.0f, count);
    m_targetLeft.fill(0.0f, count);  m_targetRight.fill(0.0f, count);
}

// ---------------------------------------------------------------------------
// Setters
// ---------------------------------------------------------------------------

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

void SpectrumWidget::setBandCount(int count)
{
    if (count == m_bandCount || count < 1) return;
    m_bandCount = count;
    resizeBands(count);
    update();
}

void SpectrumWidget::setBarGapPx(int px)         { m_barGapPx           = px;    update(); }
void SpectrumWidget::setPeakDotHeightPx(int px)  { m_peakDotHeightPx    = px;    update(); }
void SpectrumWidget::setPeakDotMinMag(float mag)  { m_peakDotMinMag      = mag;   }
void SpectrumWidget::setPeakDotOffsetPx(float px) { m_peakDotOffsetPx    = px;    update(); }
void SpectrumWidget::setBarLerpSpeed(float speed) { m_barLerpSpeed       = speed; }
void SpectrumWidget::setTargetDecayRate(float r)  { m_targetDecayRate    = r;     }
void SpectrumWidget::setPeakDecayRate(float r)    { m_peakDecayRate      = r;     }
void SpectrumWidget::setGradientMidPoint(float p) { m_gradientMidPoint   = p;     update(); }
void SpectrumWidget::setGradientMidLighter(int v) { m_gradientMidLighter = v;     update(); }
void SpectrumWidget::setGradientTopLighter(int v) { m_gradientTopLighter = v;     update(); }
void SpectrumWidget::setFreqAmpScaleEnabled(bool enabled) { m_freqAmpScaleEnabled = enabled; update(); }
void SpectrumWidget::setFreqAmpScale(float scale)         { m_freqAmpScale        = scale;   update(); }

void SpectrumWidget::setFrameRate(int hz)
{
    if (hz == m_frameRate || hz < 1) return;
    m_frameRate = hz;
    m_decayTimer.setInterval(1000 / hz);
}

void SpectrumWidget::setFreqDecayScaleEnabled(bool enabled) { m_freqDecayScaleEnabled = enabled; }
void SpectrumWidget::setFreqDecayScale(float scale)         { m_freqDecayScale        = scale;   }

// ---------------------------------------------------------------------------
// Persistence
// ---------------------------------------------------------------------------

void SpectrumWidget::saveSettings() const
{
    QSettings s("MusicPlayer", "musicplayer");
    s.beginGroup("spectrum");
    s.setValue("bandCount",          m_bandCount);
    s.setValue("barGapPx",           m_barGapPx);
    s.setValue("peakDotHeightPx",    m_peakDotHeightPx);
    s.setValue("peakDotMinMag",      m_peakDotMinMag);
    s.setValue("peakDotOffsetPx",    m_peakDotOffsetPx);
    s.setValue("barLerpSpeed",       m_barLerpSpeed);
    s.setValue("targetDecayRate",    m_targetDecayRate);
    s.setValue("peakDecayRate",      m_peakDecayRate);
    s.setValue("gradientMidPoint",   m_gradientMidPoint);
    s.setValue("gradientMidLighter", m_gradientMidLighter);
    s.setValue("gradientTopLighter", m_gradientTopLighter);
    s.setValue("frameRate",          m_frameRate);
    s.setValue("showPeaks",          m_showPeaks);
    s.setValue("freqDecayScaleEnabled", m_freqDecayScaleEnabled);
    s.setValue("freqDecayScale",        m_freqDecayScale);
    s.setValue("freqAmpScaleEnabled", m_freqAmpScaleEnabled);
    s.setValue("freqAmpScale",        m_freqAmpScale);
    s.setValue("amplitudeScale", m_amplitudeScale);
    s.endGroup();
}

void SpectrumWidget::loadSettings()
{
    QSettings s("MusicPlayer", "musicplayer");
    s.beginGroup("spectrum");
    m_bandCount          = s.value("bandCount",          m_bandCount).toInt();
    m_barGapPx           = s.value("barGapPx",           m_barGapPx).toInt();
    m_peakDotHeightPx    = s.value("peakDotHeightPx",    m_peakDotHeightPx).toInt();
    m_peakDotMinMag      = s.value("peakDotMinMag",      m_peakDotMinMag).toFloat();
    m_peakDotOffsetPx    = s.value("peakDotOffsetPx",    m_peakDotOffsetPx).toFloat();
    m_barLerpSpeed       = s.value("barLerpSpeed",       m_barLerpSpeed).toFloat();
    m_targetDecayRate    = s.value("targetDecayRate",    m_targetDecayRate).toFloat();
    m_peakDecayRate      = s.value("peakDecayRate",      m_peakDecayRate).toFloat();
    m_gradientMidPoint   = s.value("gradientMidPoint",   m_gradientMidPoint).toFloat();
    m_gradientMidLighter = s.value("gradientMidLighter", m_gradientMidLighter).toInt();
    m_gradientTopLighter = s.value("gradientTopLighter", m_gradientTopLighter).toInt();
    m_frameRate          = s.value("frameRate",          m_frameRate).toInt();
    m_showPeaks          = s.value("showPeaks",          m_showPeaks).toBool();
    m_freqDecayScaleEnabled = s.value("freqDecayScaleEnabled", m_freqDecayScaleEnabled).toBool();
    m_freqDecayScale        = s.value("freqDecayScale",        m_freqDecayScale).toFloat();
    m_freqAmpScaleEnabled = s.value("freqAmpScaleEnabled", m_freqAmpScaleEnabled).toBool();
    m_freqAmpScale        = s.value("freqAmpScale",        m_freqAmpScale).toFloat();
    m_amplitudeScale = s.value("amplitudeScale", m_amplitudeScale).toFloat();
    s.endGroup();
}

// ---------------------------------------------------------------------------
// Slots
// ---------------------------------------------------------------------------

void SpectrumWidget::onSpectrumReady(QVector<float> left, QVector<float> right)
{
    if (!shouldAnimate()) return;
    for (int i = 0; i < m_bandCount; ++i) {
        m_targetLeft[i]  = left[i];
        m_targetRight[i] = right[i];
        if (left[i]  > m_peakLeft[i])  m_peakLeft[i]  = left[i];
        if (right[i] > m_peakRight[i]) m_peakRight[i] = right[i];
    }
}

void SpectrumWidget::decay()
{
    // Re-checked fresh on every tick rather than relying on the timer being
    // externally stopped/started — mirrors BalatroBgWidget's shouldRender()
    // pattern. This makes the widget self-healing: if a window-manager
    // virtual desktop switch leaves things in a state where no Expose event
    // ever arrives to wake it back up, the very next tick catches it instead
    // of staying stuck until a minimize/restore forces a real show/hide cycle.
    if (!shouldAnimate()) return;

    bool changed = false;
    for (int i = 0; i < m_bandCount; ++i) {
        // Frequency-scaled decay: bass (i=0) decays faster, treble (i=max) decays at base rate
        float t            = static_cast<float>(i) / (m_bandCount - 1);  // 0=bass, 1=treble
        float bandMult     = m_freqDecayScaleEnabled
                             ? (m_freqDecayScale * (1.0f - t) + 1.0f * t)
                             : 1.0f;
        float bandDecay    = m_targetDecayRate * bandMult;
        float bandPeakDecay = m_peakDecayRate  * bandMult;

        float newL = m_left[i]  + (m_targetLeft[i]  - m_left[i])  * m_barLerpSpeed;
        float newR = m_right[i] + (m_targetRight[i] - m_right[i]) * m_barLerpSpeed;

        m_targetLeft[i]  = std::max(0.0f, m_targetLeft[i]  - bandDecay);
        m_targetRight[i] = std::max(0.0f, m_targetRight[i] - bandDecay);

        if (m_peakLeft[i]  > 0.0f) m_peakLeft[i]  = std::max(0.0f, m_peakLeft[i]  - bandPeakDecay);
        if (m_peakRight[i] > 0.0f) m_peakRight[i] = std::max(0.0f, m_peakRight[i] - bandPeakDecay);

        if (newL != m_left[i] || newR != m_right[i]) changed = true;
        m_left[i]  = newL;
        m_right[i] = newR;
    }
    if (changed) update();
}

// ---------------------------------------------------------------------------
// Paint
// ---------------------------------------------------------------------------

void SpectrumWidget::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing, false);

    const int W     = width();
    const int H     = height();
    const int halfW = W / 2;

    const float barW = static_cast<float>(halfW - (m_bandCount - 1) * m_barGapPx) / m_bandCount;
    if (barW < 1.0f) return;

    QLinearGradient grad(0, H, 0, 0);
    grad.setColorAt(0.0,                 m_barColor);
    grad.setColorAt(m_gradientMidPoint,  m_barColor.lighter(m_gradientMidLighter));
    grad.setColorAt(1.0,                 m_barColor.lighter(m_gradientTopLighter));
    QBrush barBrush(grad);

    auto drawSide = [&](const QVector<float> &mags, const QVector<float> &peaks, bool mirrorX)
    {
        for (int i = 0; i < m_bandCount; ++i) {
            int band = mirrorX ? (m_bandCount - 1 - i) : i;

            float t    = static_cast<float>(band) / (m_bandCount - 1); // 0=bass, 1=treble
            float ampMult = m_freqAmpScaleEnabled
                                ? (1.0f + (m_freqAmpScale - 1.0f) * t)  // treble boosted when >1
                                : 1.0f;
            float mag  = mags[band]  * m_amplitudeScale * ampMult;
            float peak = peaks[band] * m_amplitudeScale * ampMult;

            float x = i * (barW + m_barGapPx);
            if (mirrorX)
                x = halfW + i * (barW + m_barGapPx);

            int barH  = static_cast<int>(mag  * H);
            int peakY = H - static_cast<int>(peak * H) - m_peakDotOffsetPx;

            if (barH > 0)
                p.fillRect(QRectF(x, H - barH, barW, barH), barBrush);

            if (m_showPeaks && peak > m_peakDotMinMag)
                p.fillRect(QRectF(x, peakY, barW, m_peakDotHeightPx), m_peakColor);
        }
    };

    drawSide(m_left,  m_peakLeft,  false);
    drawSide(m_right, m_peakRight, true);
}
void SpectrumWidget::contextMenuEvent(QContextMenuEvent *event)
{
    QMenu menu(this);
    QAction *act = menu.addAction("Spectrum Settings…");
    connect(act, &QAction::triggered, this, &SpectrumWidget::settingsRequested);
    menu.exec(event->globalPos());
}
bool SpectrumWidget::shouldAnimate() const
{
    if (!m_animationsEnabled || !isVisible())
        return false;
    QWidget *topLevel = window();
    if (!topLevel)
        return true;
    if (topLevel->isMinimized())
        return false;
    if (m_stopMode == StopMode::NotExposed) {
        if (QWindow *handle = topLevel->windowHandle()) {
            if (!handle->isExposed())
                return false;
        }
    }
    return true;
}

void SpectrumWidget::updateTimerState()
{
    // No longer stops the timer outright — see the comment in decay().
    // The timer just needs to be running; decay() decides per-tick whether
    // there's actually anything to do.
    if (!m_decayTimer.isActive())
        m_decayTimer.start();
}

void SpectrumWidget::setAnimationsEnabled(bool enabled)
{
    m_animationsEnabled = enabled;
    updateTimerState();
}



void SpectrumWidget::showEvent(QShowEvent *event)
{
    QWidget::showEvent(event);
    if (!m_topLevelWindow) {
        if (QWindow *handle = window()->windowHandle()) {
            m_topLevelWindow = handle;
            connect(handle, &QWindow::visibilityChanged,
                    this, &SpectrumWidget::updateTimerState);
            handle->installEventFilter(this);
        }
    }
    updateTimerState();
}

void SpectrumWidget::hideEvent(QHideEvent *event)
{
    QWidget::hideEvent(event);
    updateTimerState();
}
void SpectrumWidget::setStopMode(StopMode mode)
{
    m_stopMode = mode;
    updateTimerState();
}
bool SpectrumWidget::eventFilter(QObject *watched, QEvent *event)
{
    if (watched == m_topLevelWindow && event->type() == QEvent::Expose)
        updateTimerState();
    return QWidget::eventFilter(watched, event);
}
