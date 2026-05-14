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

public slots:
    void onSpectrumReady(QVector<float> left, QVector<float> right);

protected:
    void paintEvent(QPaintEvent *) override;

private slots:
    void decay();

private:
    static constexpr int BANDS = 128;
    static constexpr float DECAY_RATE  = 0.06f;   // per tick drop
    static constexpr float PEAK_DECAY  = 0.015f;  // peak dot drop

    QVector<float> m_left,      m_right;
    QVector<float> m_peakLeft,  m_peakRight;
    QTimer         m_decayTimer;

    QColor m_barColor  { 100, 200, 255 };
    QColor m_peakColor { 255, 255, 255 };
};
