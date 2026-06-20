#pragma once
#include <QWidget>
#include <QVector>
#include <QTimer>
#include <QColor>

class QShowEvent;
class QHideEvent;
class QShowEvent;
class QHideEvent;
class QWindow;

class SpectrumWidget : public QWidget
{
    Q_OBJECT
public:
    explicit SpectrumWidget(QWidget *parent = nullptr);

    void setColors(const QColor &barColor, const QColor &peakColor);
    void setShowPeaks(bool show);

    // Spectrum settings — all live-adjustable and persisted via QSettings
    void setBandCount(int count);
    void setBarGapPx(int px);
    void setPeakDotHeightPx(int px);
    void setPeakDotMinMag(float mag);
    void setPeakDotOffsetPx(float px);
    void setBarLerpSpeed(float speed);
    void setTargetDecayRate(float rate);
    void setPeakDecayRate(float rate);
    void setGradientMidPoint(float pos);
    void setGradientMidLighter(int val);
    void setGradientTopLighter(int val);
    void setFrameRate(int hz);
    void setFreqDecayScaleEnabled(bool enabled);
    void setFreqDecayScale(float scale);  // bass multiplier (1.0 = flat, >1 = bass falls faster)
    void setAmplitudeScale(float scale) { m_amplitudeScale = scale; update(); }
    void setFreqAmpScaleEnabled(bool enabled);
    void setFreqAmpScale(float scale);
    bool  freqAmpScaleEnabled() const { return m_freqAmpScaleEnabled; }
    float freqAmpScale()        const { return m_freqAmpScale; }

    // Getters (for populating settings UI)
    int   bandCount()             const { return m_bandCount; }
    int   barGapPx()              const { return m_barGapPx; }
    int   peakDotHeightPx()       const { return m_peakDotHeightPx; }
    float peakDotMinMag()         const { return m_peakDotMinMag; }
    float peakDotOffsetPx()       const { return m_peakDotOffsetPx; }
    float barLerpSpeed()          const { return m_barLerpSpeed; }
    float targetDecayRate()       const { return m_targetDecayRate; }
    float peakDecayRate()         const { return m_peakDecayRate; }
    float gradientMidPoint()      const { return m_gradientMidPoint; }
    int   gradientMidLighter()    const { return m_gradientMidLighter; }
    int   gradientTopLighter()    const { return m_gradientTopLighter; }
    int   frameRate()             const { return m_frameRate; }
    bool  showPeaks()             const { return m_showPeaks; }
    bool  freqDecayScaleEnabled() const { return m_freqDecayScaleEnabled; }
    float freqDecayScale()        const { return m_freqDecayScale; }
    float amplitudeScale()        const { return m_amplitudeScale; }

    void setAnimationsEnabled(bool enabled);

    enum class StopMode { Minimized, NotExposed };
    void setStopMode(StopMode mode);

    void saveSettings() const;
    void loadSettings();

public slots:
    void onSpectrumReady(QVector<float> left, QVector<float> right);

protected:
    void paintEvent(QPaintEvent *) override;
    void contextMenuEvent(QContextMenuEvent *event) override;
    void showEvent(QShowEvent *event) override;
    void hideEvent(QHideEvent *event) override;
    bool eventFilter(QObject *watched, QEvent *event) override;

private slots:
    void decay();

private:
    void resizeBands(int count);

    int   m_bandCount           = 128;
    int   m_barGapPx            = 1;
    int   m_peakDotHeightPx     = 2;
    float m_peakDotMinMag       = 0.01f;
    float m_peakDotOffsetPx     = 2.0f;
    float m_barLerpSpeed        = 0.15f;
    float m_targetDecayRate     = 0.008f;
    float m_peakDecayRate       = 0.008f;
    float m_gradientMidPoint    = 0.6f;
    int   m_gradientMidLighter  = 130;
    int   m_gradientTopLighter  = 180;
    int   m_frameRate           = 165;
    bool  m_freqDecayScaleEnabled = false;
    float m_freqDecayScale        = 3.0f;  // bass decay multiplier
    float m_amplitudeScale = 1.0f;
    bool  m_freqAmpScaleEnabled = false;
    float m_freqAmpScale        = 2.0f;  // >1 boosts treble, <1 boosts bass

    QVector<float> m_left,       m_right;
    QVector<float> m_peakLeft,   m_peakRight;
    QVector<float> m_targetLeft, m_targetRight;
    QTimer         m_decayTimer;

    QColor m_barColor  { 100, 200, 255 };
    QColor m_peakColor { 255, 255, 255 };
    bool   m_showPeaks { false };

    QWindow *m_topLevelWindow = nullptr;

    bool shouldAnimate() const;
    void updateTimerState();
    bool m_animationsEnabled = true;
    StopMode m_stopMode = StopMode::Minimized;

signals:
    void settingsRequested();
};
