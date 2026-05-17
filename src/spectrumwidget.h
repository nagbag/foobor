#pragma once
#include <QWidget>
#include <QVector>
#include <QTimer>
#include <QColor>


class SpectrumWidget : public QWidget
{
    Q_OBJECT
public:
    explicit SpectrumWidget(QWidget *parent = nullptr);

    void setColors(const QColor &barColor, const QColor &peakColor);
    void setShowPeaks(bool show);

public slots:
    void onSpectrumReady(QVector<float> left, QVector<float> right);

protected:
    void paintEvent(QPaintEvent *) override;

private slots:
    void decay();

private:
    static constexpr int   BAND_COUNT           = 128;    // number of bars per channel
    static constexpr int   BAR_GAP_PX           = 1;      // pixels between bars
    static constexpr int   PEAK_DOT_HEIGHT_PX   = 2;      // height of the peak marker in pixels
    static constexpr float PEAK_DOT_MIN_MAG     = 0.01f;  // minimum magnitude to draw peak dot
    static constexpr float PEAK_DOT_OFFSET_PX   = 2.0f;   // gap between bar top and peak dot
    static constexpr float BAR_LERP_SPEED       = 0.15f;  // how fast bars chase their target (0=frozen, 1=instant)
    static constexpr float TARGET_DECAY_RATE    = 0.008f; // how fast the target magnitude falls per tick
    static constexpr float PEAK_DECAY_RATE      = 0.008f; // how fast the peak dot falls per tick
    static constexpr float GRADIENT_MID_POINT   = 0.6f;   // where the mid gradient stop sits (0=bottom, 1=top)
    static constexpr int   GRADIENT_MID_LIGHTER = 130;    // lighter() factor at gradient midpoint
    static constexpr int   GRADIENT_TOP_LIGHTER = 180;    // lighter() factor at gradient top
    static constexpr int   FRAME_RATE           = 165;    // decay timer rate in Hz

    QVector<float> m_left,      m_right;
    QVector<float> m_peakLeft,  m_peakRight;
    QVector<float> m_targetLeft, m_targetRight;
    QTimer         m_decayTimer;

    QColor m_barColor  { 100, 200, 255 };
    QColor m_peakColor { 255, 255, 255 };
    bool   m_showPeaks { false };
};
