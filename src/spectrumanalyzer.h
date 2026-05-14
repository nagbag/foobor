#pragma once
#include <QObject>
#include <QAudioProbe>
#include <QAudioBuffer>
#include <QVector>
#include <QMediaPlayer>

class SpectrumAnalyzer : public QObject
{
    Q_OBJECT
public:
    static constexpr int BANDS = 128;

    explicit SpectrumAnalyzer(QObject *parent = nullptr);
    bool attachTo(QMediaPlayer *player);

signals:
    // magnitudes are 0.0–1.0, left channel and right channel separately
    void spectrumReady(QVector<float> left, QVector<float> right);

private slots:
    void onAudioBuffer(const QAudioBuffer &buffer);

private:
    QAudioProbe *m_probe;

    // Simple Cooley-Tukey in-place FFT (power-of-2 size)
    void fft(QVector<float> &re, QVector<float> &im);
    QVector<float> computeBands(const QVector<float> &samples, int fftSize);
};
