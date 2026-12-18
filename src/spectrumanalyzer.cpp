#include "spectrumanalyzer.h"
#include <QtMath>
#include <algorithm>
#include <QApplication>

SpectrumAnalyzer::SpectrumAnalyzer(QObject *parent)
    : QObject(parent)
{
}

// ---------------------------------------------------------------------------
void SpectrumAnalyzer::fft(QVector<float> &re, QVector<float> &im)
{
    const int N = re.size();
    for (int i = 1, j = 0; i < N; ++i) {
        int bit = N >> 1;
        for (; j & bit; bit >>= 1) j ^= bit;
        j ^= bit;
        if (i < j) { std::swap(re[i], re[j]); std::swap(im[i], im[j]); }
    }
    for (int len = 2; len <= N; len <<= 1) {
        float ang = -2.0f * M_PI / len;
        float wr = qCos(ang), wi = qSin(ang);
        for (int i = 0; i < N; i += len) {
            float cr = 1.0f, ci = 0.0f;
            for (int j = 0; j < len / 2; ++j) {
                float ur = re[i+j],            ui = im[i+j];
                float vr = cr*re[i+j+len/2] - ci*im[i+j+len/2];
                float vi = cr*im[i+j+len/2] + ci*re[i+j+len/2];
                re[i+j]       = ur + vr;  im[i+j]       = ui + vi;
                re[i+j+len/2] = ur - vr;  im[i+j+len/2] = ui - vi;
                float newCr = cr*wr - ci*wi;
                ci = cr*wi + ci*wr;
                cr = newCr;
            }
        }
    }
}

// ---------------------------------------------------------------------------
QVector<float> SpectrumAnalyzer::computeBands(const QVector<float> &samples, int fftSize)
{
    QVector<float> re(fftSize, 0.0f), im(fftSize, 0.0f);
    int copyLen = std::min(int(samples.size()), fftSize);
    for (int i = 0; i < copyLen; ++i) {
        float w = 0.5f * (1.0f - qCos(2.0f * M_PI * i / (fftSize - 1)));
        re[i] = samples[i] * w;
    }
    fft(re, im);

    int halfSize = fftSize / 2;
    QVector<float> mag(halfSize);
    for (int k = 0; k < halfSize; ++k)
        mag[k] = qSqrt(re[k]*re[k] + im[k]*im[k]) / (fftSize / 2.0f);

    QVector<float> bands(BANDS, 0.0f);
    float logMin = qLn(2.0f);
    float logMax = qLn(static_cast<float>(halfSize));

    for (int b = 0; b < BANDS; ++b) {
        float fLo = qExp(logMin + (static_cast<float>(b)   / BANDS) * (logMax - logMin));
        float fHi = qExp(logMin + (static_cast<float>(b+1) / BANDS) * (logMax - logMin));
        int binLo = qBound(1, static_cast<int>(fLo), halfSize - 1);
        int binHi = qBound(binLo, static_cast<int>(fHi), halfSize - 1);

        if (binLo == binHi) {
            float frac = fLo - binLo;
            int next = qMin(binLo + 1, halfSize - 1);
            bands[b] = mag[binLo] * (1.0f - frac) + mag[next] * frac;
        } else {
            float sum = 0.0f;
            for (int k = binLo; k <= binHi; ++k) sum += mag[k];
            bands[b] = sum / (binHi - binLo + 1);
        }
    }

    for (int b = 0; b < BANDS; ++b) {
        float db = 20.0f * qLn(bands[b] + 1e-6f) / qLn(10.0f);
        bands[b] = qBound(0.0f, (db + 60.0f) / 60.0f, 1.0f);
    }
    return bands;
}

// ---------------------------------------------------------------------------
void SpectrumAnalyzer::onPcmAvailable(QVector<float> data, int channels)
{
    if (!m_enabled) return;
    int frameCount = data.size() / channels;
    int fftSize = 512;
    while (fftSize < frameCount && fftSize < 4096) fftSize <<= 1;

    QVector<float> left(fftSize, 0.0f), right(fftSize, 0.0f);
    for (int i = 0; i < frameCount && i < fftSize; ++i) {
        left[i]  = data[i * channels];
        right[i] = (channels > 1) ? data[i * channels + 1] : left[i];
    }
    emit spectrumReady(computeBands(left, fftSize), computeBands(right, fftSize));
}
void SpectrumAnalyzer::setEnabled(bool enabled) { m_enabled = enabled; }
