#include "spectrumanalyzer.h"
#include <QAudioFormat>
#include <QtMath>
#include <algorithm>

SpectrumAnalyzer::SpectrumAnalyzer(QObject *parent)
    : QObject(parent)
    , m_probe(new QAudioProbe(this))
{
    connect(m_probe, &QAudioProbe::audioBufferProbed,
            this,    &SpectrumAnalyzer::onAudioBuffer);
}

bool SpectrumAnalyzer::attachTo(QMediaPlayer *player)
{
    return m_probe->setSource(player);
}

// ---------------------------------------------------------------------------
// Cooley-Tukey radix-2 DIT FFT (in-place, power-of-2 size)
void SpectrumAnalyzer::fft(QVector<float> &re, QVector<float> &im)
{
    const int N = re.size();
    // Bit-reversal permutation
    for (int i = 1, j = 0; i < N; ++i) {
        int bit = N >> 1;
        for (; j & bit; bit >>= 1) j ^= bit;
        j ^= bit;
        if (i < j) { std::swap(re[i], re[j]); std::swap(im[i], im[j]); }
    }
    // Butterfly passes
    for (int len = 2; len <= N; len <<= 1) {
        float ang = -2.0f * M_PI / len;
        float wr = qCos(ang), wi = qSin(ang);
        for (int i = 0; i < N; i += len) {
            float cr = 1.0f, ci = 0.0f;
            for (int j = 0; j < len / 2; ++j) {
                float ur = re[i+j],          ui = im[i+j];
                float vr = cr*re[i+j+len/2] - ci*im[i+j+len/2];
                float vi = cr*im[i+j+len/2] + ci*re[i+j+len/2];
                re[i+j]         = ur + vr;  im[i+j]         = ui + vi;
                re[i+j+len/2]   = ur - vr;  im[i+j+len/2]   = ui - vi;
                float newCr = cr*wr - ci*wi;
                ci = cr*wi + ci*wr;
                cr = newCr;
            }
        }
    }
}

// ---------------------------------------------------------------------------
// Map FFT bins logarithmically onto BANDS output bands, return normalised mags
QVector<float> SpectrumAnalyzer::computeBands(const QVector<float> &samples, int fftSize)
{
    // Apply Hann window
    QVector<float> re(fftSize, 0.0f), im(fftSize, 0.0f);
    int copyLen = std::min(samples.size(), fftSize);
    for (int i = 0; i < copyLen; ++i) {
        float w = 0.5f * (1.0f - qCos(2.0f * M_PI * i / (fftSize - 1)));
        re[i] = samples[i] * w;
    }

    fft(re, im);

    // Only use first half (positive frequencies)
    int halfSize = fftSize / 2;

    // Logarithmic band mapping: bin 0 maps to ~20 Hz, bin halfSize to Nyquist
    // We just map log-spaced indices into the FFT bins
    QVector<float> bands(BANDS, 0.0f);
    float logMin = qLn(1.0f);
    float logMax = qLn(static_cast<float>(halfSize));

    for (int b = 0; b < BANDS; ++b) {
        float t0 = static_cast<float>(b)     / BANDS;
        float t1 = static_cast<float>(b + 1) / BANDS;
        int binLo = static_cast<int>(qExp(logMin + t0 * (logMax - logMin)));
        int binHi = static_cast<int>(qExp(logMin + t1 * (logMax - logMin)));
        binLo = qBound(0, binLo, halfSize - 1);
        binHi = qBound(binLo + 1, binHi, halfSize);

        float peak = 0.0f;
        for (int k = binLo; k < binHi; ++k) {
            float mag = qSqrt(re[k]*re[k] + im[k]*im[k]) / (fftSize / 2.0f);
            peak = std::max(peak, mag);
        }
        bands[b] = peak;
    }

    // Normalise to 0–1 with a mild log scaling for visual punch
    for (int b = 0; b < BANDS; ++b) {
        float db = 20.0f * qLn(bands[b] + 1e-6f) / qLn(10.0f); // dB
        bands[b] = qBound(0.0f, (db + 60.0f) / 60.0f, 1.0f);   // –60dB → 0, 0dB → 1
    }

    return bands;
}

// ---------------------------------------------------------------------------
void SpectrumAnalyzer::onAudioBuffer(const QAudioBuffer &buffer)
{
    qDebug() << "Audio buffer received, frames:" << buffer.frameCount();
    if (!buffer.isValid()) return;


    QAudioFormat fmt = buffer.format();
    int channels = fmt.channelCount();
    if (channels < 1) return;

    // We need float samples — convert whatever we get
    // Qt 5 QAudioBuffer gives us raw bytes
    const int frameCount = buffer.frameCount();
    if (frameCount == 0) return;

    // Choose FFT size: next power-of-2 >= frameCount, capped at 4096
    int fftSize = 512;
    while (fftSize < frameCount && fftSize < 4096) fftSize <<= 1;

    QVector<float> left(fftSize, 0.0f), right(fftSize, 0.0f);

    // Deinterleave based on sample format
    auto sampleType = fmt.sampleType();
    auto sampleSize = fmt.sampleSize();

    if (sampleType == QAudioFormat::Float && sampleSize == 32) {
        const float *data = buffer.constData<float>();
        for (int i = 0; i < frameCount && i < fftSize; ++i) {
            left[i]  = data[i * channels + 0];
            right[i] = (channels > 1) ? data[i * channels + 1] : left[i];
        }
    } else if (sampleType == QAudioFormat::SignedInt && sampleSize == 16) {
        const qint16 *data = buffer.constData<qint16>();
        for (int i = 0; i < frameCount && i < fftSize; ++i) {
            left[i]  = data[i * channels + 0] / 32768.0f;
            right[i] = (channels > 1) ? data[i * channels + 1] / 32768.0f : left[i];
        }
    } else if (sampleType == QAudioFormat::SignedInt && sampleSize == 32) {
        const qint32 *data = buffer.constData<qint32>();
        for (int i = 0; i < frameCount && i < fftSize; ++i) {
            left[i]  = data[i * channels + 0] / 2147483648.0f;
            right[i] = (channels > 1) ? data[i * channels + 1] / 2147483648.0f : left[i];
        }
    } else if (sampleType == QAudioFormat::UnSignedInt && sampleSize == 8) {
        const quint8 *data = buffer.constData<quint8>();
        for (int i = 0; i < frameCount && i < fftSize; ++i) {
            left[i]  = (data[i * channels + 0] - 128) / 128.0f;
            right[i] = (channels > 1) ? (data[i * channels + 1] - 128) / 128.0f : left[i];
        }
    } else {
        // Unsupported format — skip
        return;
    }

    emit spectrumReady(computeBands(left, fftSize), computeBands(right, fftSize));
}
