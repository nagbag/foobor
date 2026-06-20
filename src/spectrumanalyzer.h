#pragma once
#include <QObject>
#include <QVector>

class SpectrumAnalyzer : public QObject
{
    Q_OBJECT
public:
    static constexpr int BANDS = 128;

    explicit SpectrumAnalyzer(QObject *parent = nullptr);

    void setEnabled(bool enabled);


public slots:
    // Connected to GstPlayer::pcmAvailable — called from GStreamer thread,
    // Qt queues it safely via Qt::QueuedConnection.
    void onPcmAvailable(const float *data, int frameCount, int channels);

signals:
    void spectrumReady(QVector<float> left, QVector<float> right);

private:
    void fft(QVector<float> &re, QVector<float> &im);
    QVector<float> computeBands(const QVector<float> &samples, int fftSize);
    bool m_enabled = true;

};
