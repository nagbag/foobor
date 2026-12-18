#pragma once
#include <QObject>
#include <QTimer>
#include <QUrl>
#include <QStringList>
#include <gst/gst.h>
#include <QVector>

// GstPlayer wraps a GStreamer playbin pipeline.
// It provides:
//   - Gapless playback via the about-to-finish signal
//   - Raw PCM callbacks for the spectrum analyser via an appsink tee
//   - Simple play/pause/seek/volume API that replaces QMediaPlayer

class GstPlayer : public QObject
{
    Q_OBJECT
public:
    explicit GstPlayer(QObject *parent = nullptr);
    ~GstPlayer();

    // Call once at startup
    static void gstInit(int *argc, char **argv[]) { gst_init(argc, argv); }

    // Playlist management
    void setPlaylist(const QStringList &paths);
    void playIndex(int index);
    void loadIndex(int index);   // load + preroll like playIndex(), but leave paused (used to restore last session's track without auto-playing)
    void playNext();

    // Transport
    void play();
    void pause();
    void seek(qint64 ms);
    void setVolume(double percent);   // 0–100, supports decimals
    double volume() const;            // current actual volume, 0–100
    void setSpectrumRate(int hz);
    void setReplayGainFactor(double linearFactor);   // 1.0 = unity gain

    // State queries
    bool isPlaying() const;
    qint64 position() const;   // ms
    qint64 duration() const;   // ms
    int    currentIndex() const { return m_currentIndex; }

signals:
    void trackChanged(int index);          // new track started
    void positionChanged(qint64 ms);
    void durationChanged(qint64 ms);
    void playingChanged(bool playing);
    // Raw interleaved float PCM, 2 channels, 44100 Hz
    void pcmAvailable(QVector<float> data, int channels);

private:
    void buildPipeline();
    void teardownPipeline();
    void loadCurrent();

    void   applyVolume();
    double m_userVolumePercent = 70.0;
    double m_rgFactor = 1.0;

    // GStreamer bus / callbacks (static, bridged to instance)
    static gboolean  busCallback(GstBus *bus, GstMessage *msg, gpointer data);
    static GstBusSyncReply busSyncHandler(GstBus *bus, GstMessage *msg, gpointer data);
    static void      aboutToFinish(GstElement *playbin, gpointer data);

    GstElement  *m_playbin  = nullptr;
    GstElement  *m_appsink  = nullptr;
    GstElement  *m_split    = nullptr;
    // User volume (slider). Two `volume` elements driven together: one right
    // before the audio sink (so a change is heard immediately instead of after
    // the ~1s of audio buffered in q_audio), one on the spectrum branch just
    // before the appsink (so the bars still follow the volume as before).
    GstElement  *m_userVolume     = nullptr;
    GstElement  *m_userVolumeSpec = nullptr;
    GstElement  *m_rgVolume = nullptr;   // applies ReplayGain before the tee, so
        // both playback and spectrum see it
    gulong       m_atfSignal = 0;
    QStringList  m_playlist;
    int          m_currentIndex  = -1;
    int          m_nextIndex     = -1;   // queued by about-to-finish
    bool         m_aboutToFinishFired = false;

    QTimer       m_posTimer;
    static GstFlowReturn newSample(GstElement *appsink, gpointer data);
};
