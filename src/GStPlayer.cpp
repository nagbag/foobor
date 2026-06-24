#include "GStPlayer.h"
#include <QDebug>
#include <gst/app/gstappsink.h>
#include <gst/audio/audio.h>
#include <cmath>

// ---------------------------------------------------------------------------
GstPlayer::GstPlayer(QObject *parent)
    : QObject(parent)
{
    buildPipeline();

    // Poll position every 250 ms
    connect(&m_posTimer, &QTimer::timeout, this, [this]{
        emit positionChanged(position());
    });
    m_posTimer.start(250);
}

GstPlayer::~GstPlayer()
{
    teardownPipeline();
}

// ---------------------------------------------------------------------------
void GstPlayer::buildPipeline()
{
    // playbin handles decoding, audio sink, and the about-to-finish signal
    m_playbin = gst_element_factory_make("playbin", "playbin");
    if (!m_playbin) {
        qCritical() << "GstPlayer: could not create playbin element";
        return;
    }

    // Build an appsink that receives raw float stereo PCM for the spectrum
    m_appsink = gst_element_factory_make("appsink", "spectrum_sink");
    GstCaps *caps = gst_caps_new_simple("audio/x-raw",
                                        "format",   G_TYPE_STRING,  "F32LE",
                                        "channels", G_TYPE_INT,     2,
                                        "rate",     G_TYPE_INT,     44100,
                                        "layout",   G_TYPE_STRING,  "interleaved",
                                        nullptr);
    gst_app_sink_set_caps(GST_APP_SINK(m_appsink), caps);
    gst_caps_unref(caps);

    gst_app_sink_set_drop(GST_APP_SINK(m_appsink), TRUE);
    gst_app_sink_set_max_buffers(GST_APP_SINK(m_appsink), 2);
    g_object_set(m_appsink, "emit-signals", TRUE, nullptr);
    // sync=FALSE: don't wait for the pipeline clock before consuming.
    // The spectrum branch is display-only — sub-frame timing precision
    // doesn't matter, and any clock-based blocking here backs up through
    // audiobuffersplit into queue2 and deadlocks the tee on files whose
    // decoder runs slightly ahead of real-time (FFmpeg-muxed FLAC).
    g_object_set(m_appsink, "sync", FALSE, nullptr);
    g_signal_connect(m_appsink, "new-sample", G_CALLBACK(newSample), this);

    // Drive spectrum updates at a fixed wall-clock rate, completely independent
    // of how the decoder delivers audio. newSample just stores the latest PCM;
    // this timer emits it at 60Hz. Eliminates the burst/silence pulsing caused
    // by audiobuffersplit outputting all its chunks in rapid succession when
    // sync=FALSE removes clock backpressure.
    m_spectrumTimer = new QTimer(this);
    m_spectrumTimer->setInterval(1000 / 60);
    connect(m_spectrumTimer, &QTimer::timeout, this, [this]{
        QMutexLocker locker(&m_pcmMutex);
        if (m_latestPcm.isEmpty()) return;
        QVector<float> copy = m_latestPcm;
        locker.unlock();
        emit pcmAvailable(copy, 2);
    });
    m_spectrumTimer->start();

    // Use an audio tee: main output goes to autoaudiosink,
    // a branch goes to our appsink.
    // We do this via playbin's audio-filter or audio-sink property.
    // The cleanest approach: set a custom audio sink that is a bin
    // containing a tee → autoaudiosink + appsink.
    m_rgVolume = gst_element_factory_make("volume", "rg_volume");
    GstElement *tee       = gst_element_factory_make("tee",            "tee");
    GstElement *queue1    = gst_element_factory_make("queue",          "q_audio");
    GstElement *mainConvert  = gst_element_factory_make("audioconvert",  "main_conv");
    GstElement *mainResample = gst_element_factory_make("audioresample", "main_resamp");
    GstElement *audioSink = gst_element_factory_make("autoaudiosink",  "audio_out");
    GstElement *queue2    = gst_element_factory_make("queue",          "q_spectrum");

    g_object_set(queue2, "max-size-time",    (guint64)0,  nullptr);
    g_object_set(queue2, "max-size-buffers", (guint)8,    nullptr);
    g_object_set(queue2, "max-size-bytes",   (guint)0,    nullptr);
    // No leaky — audiobuffersplit needs a clean, gap-free stream to produce
    // correct fixed-size output chunks.  The 16-buffer headroom handles any
    // burst from the decoder without blocking.  The real guard against tee
    // blocking is sync=FALSE on the appsink below: that removes all
    // clock-based back-pressure from the spectrum branch, so the tee's
    // streaming thread returns immediately regardless of decoder speed.

    GstElement *convert   = gst_element_factory_make("audioconvert",   "conv");
    GstElement *resample  = gst_element_factory_make("audioresample",   "resamp");

    GstElement *bin = gst_bin_new("audio_bin");
    gst_bin_add_many(GST_BIN(bin),
                     m_rgVolume, tee, queue1, mainConvert, mainResample, audioSink,
                     queue2, convert, resample, m_appsink, nullptr);


    // Helper: logs failures so we know immediately if the pipeline is
    // partially wired.  A silent link failure here would cause a stall
    // on specific files with no bus error.
    auto link = [](GstElement *a, GstElement *b) {
        if (!gst_element_link(a, b)) {
            qCritical() << "GstPlayer: failed to link"
                        << GST_ELEMENT_NAME(a) << "→" << GST_ELEMENT_NAME(b);
        }
    };

    link(m_rgVolume,  tee);
    link(tee,         queue1);
    link(queue1,      mainConvert);
    link(mainConvert, mainResample);
    link(mainResample, audioSink);
    link(tee,         queue2);
    link(queue2,      convert);
    link(convert,     resample);
    link(resample,    m_appsink);


    // Ghost pad so playbin can connect to the bin — now sourced from
    // rg_volume's sink pad (the new entry point) rather than tee's.
    GstPad *rgVolumeSinkPad = gst_element_get_static_pad(m_rgVolume, "sink");
    gst_element_add_pad(bin, gst_ghost_pad_new("sink", rgVolumeSinkPad));
    gst_object_unref(rgVolumeSinkPad);

    g_object_set(m_playbin, "audio-sink", bin, nullptr);

    // Connect about-to-finish for gapless
    m_atfSignal = g_signal_connect(m_playbin, "about-to-finish",
                                   G_CALLBACK(aboutToFinish), this);

    // Watch the bus
    GstBus *bus = gst_element_get_bus(m_playbin);
    gst_bus_add_watch(bus, busCallback, this);
    gst_object_unref(bus);
}

void GstPlayer::teardownPipeline()
{
    m_posTimer.stop();
    if (m_playbin) {
        gst_element_set_state(m_playbin, GST_STATE_NULL);
        gst_object_unref(m_playbin);
        m_playbin = nullptr;
    }
}

// ---------------------------------------------------------------------------
void GstPlayer::setPlaylist(const QStringList &paths)
{
    QString currentPath;
    if (m_currentIndex >= 0 && m_currentIndex < m_playlist.size())
        currentPath = m_playlist[m_currentIndex];

    m_playlist = paths;

    // Re-anchor to the same file, not the same array slot — slots shift
    // when the playlist is reordered (e.g. dragging the playing track).
    m_currentIndex = currentPath.isEmpty() ? -1 : paths.indexOf(currentPath);
    m_nextIndex = -1;
}

void GstPlayer::playIndex(int index)
{
    if (index < 0 || index >= m_playlist.size()) return;
    m_currentIndex = index;
    m_aboutToFinishFired = false;
    loadCurrent();
    play();
    emit trackChanged(m_currentIndex);
}

void GstPlayer::playNext()
{
    int next = m_currentIndex + 1;
    if (next < m_playlist.size())
        playIndex(next);
}

void GstPlayer::loadCurrent()
{
    if (!m_playbin || m_currentIndex < 0) return;
    QMutexLocker locker(&m_pcmMutex);
    m_latestPcm.clear();
    gst_element_set_state(m_playbin, GST_STATE_READY);
    QByteArray uri = QUrl::fromLocalFile(m_playlist[m_currentIndex])
                         .toString().toUtf8();
    g_object_set(m_playbin, "uri", uri.constData(), nullptr);
    qDebug() << "GstPlayer::loadCurrent URI:" << QString::fromUtf8(uri);
}

// ---------------------------------------------------------------------------
void GstPlayer::play()
{
    if (!m_playbin) return;

    GstStateChangeReturn ret = gst_element_set_state(m_playbin, GST_STATE_PLAYING);
    qDebug() << "GstPlayer::play() set_state returned:"
             << (ret == GST_STATE_CHANGE_SUCCESS  ? "SUCCESS"  :
                     ret == GST_STATE_CHANGE_ASYNC     ? "ASYNC"    :
                     ret == GST_STATE_CHANGE_NO_PREROLL ? "NO_PREROLL" : "FAILURE");

    emit playingChanged(true);

    // 2-second sanity check: confirms whether the pipeline actually reached
    // PLAYING and whether position/duration queries return useful values.
    // Runs on the Qt main thread via the event loop — safe to call GStreamer
    // query functions here since they're thread-safe read-only operations.


    // If the state change is async (normal), arm a watchdog — if the
    // pipeline hasn't confirmed PLAYING via ASYNC_DONE within 5 seconds,
    // something has silently stalled (cap negotiation failure, tee deadlock,
    // etc.) and we want to know about it.
    if (ret == GST_STATE_CHANGE_ASYNC) {
        if (!m_stateWatchdog) {
            m_stateWatchdog = new QTimer(this);
            m_stateWatchdog->setSingleShot(true);
            connect(m_stateWatchdog, &QTimer::timeout, this, [this]{
                GstState state, pending;
                gst_element_get_state(m_playbin, &state, &pending, 0);
                qWarning() << "GstPlayer watchdog: pipeline still hasn't reached PLAYING after 5s."
                           << "Current state:" << gst_element_state_get_name(state)
                           << "Pending:" << gst_element_state_get_name(pending);
                // Dump the full pipeline state tree so we can see which
                // element is stuck.
                gst_debug_bin_to_dot_file_with_ts(GST_BIN(m_playbin),
                                                  GST_DEBUG_GRAPH_SHOW_ALL, "stalled_pipeline");
                qWarning() << "GstPlayer: pipeline dot file written to GST_DEBUG_DUMP_DOT_DIR "
                              "(set that env var to a writable path to get the file).";
            });
        }
        m_stateWatchdog->start(5000);
    }
}

void GstPlayer::pause()
{
    if (m_playbin) {
        gst_element_set_state(m_playbin, GST_STATE_PAUSED);
        QMutexLocker locker(&m_pcmMutex);
        m_latestPcm.clear();
        emit playingChanged(false);
    }
}

void GstPlayer::seek(qint64 ms)
{
    if (m_playbin)
        gst_element_seek_simple(m_playbin, GST_FORMAT_TIME,
                                GstSeekFlags(GST_SEEK_FLAG_FLUSH | GST_SEEK_FLAG_ACCURATE),
                                ms * GST_MSECOND);
}

void GstPlayer::setVolume(double percent)
{
    m_userVolumePercent = percent;
    applyVolume();
}

double GstPlayer::volume() const
{
    if (!m_playbin) return 0.0;
    double linear = 1.0;
    g_object_get(m_playbin, "volume", &linear, nullptr);
    if (linear < 0.0) linear = 0.0;
    return std::cbrt(linear) * 100.0;
}

void GstPlayer::setReplayGainFactor(double linearFactor)
{
    m_rgFactor = linearFactor;
    if (m_rgVolume)
        g_object_set(m_rgVolume, "volume", linearFactor, nullptr);
}


void GstPlayer::applyVolume()
{
    if (!m_playbin) return;
    double linear = std::pow(m_userVolumePercent / 100.0, 3.0);
    g_object_set(m_playbin, "volume", linear, nullptr);
}

bool GstPlayer::isPlaying() const
{
    if (!m_playbin) return false;
    GstState state;
    gst_element_get_state(m_playbin, &state, nullptr, 0);
    return state == GST_STATE_PLAYING;
}

qint64 GstPlayer::position() const
{
    if (!m_playbin) return 0;
    gint64 pos = 0;
    gst_element_query_position(m_playbin, GST_FORMAT_TIME, &pos);
    return pos / GST_MSECOND;
}

qint64 GstPlayer::duration() const
{
    if (!m_playbin) return 0;
    gint64 dur = 0;
    gst_element_query_duration(m_playbin, GST_FORMAT_TIME, &dur);
    return dur / GST_MSECOND;
}

// ---------------------------------------------------------------------------
// Static GStreamer callbacks

// Called from GStreamer streaming thread ~1 buffer before end of track.
// Set the URI to the next track here for gapless.
void GstPlayer::aboutToFinish(GstElement *playbin, gpointer data)
{
    GstPlayer *self = static_cast<GstPlayer*>(data);

    // Always queue the next URI — playbin needs it set here regardless
    int toQueue = (self->m_nextIndex >= 0)
                      ? self->m_nextIndex
                      : self->m_currentIndex + 1;

    if (toQueue >= self->m_playlist.size()) return;

    self->m_nextIndex = toQueue;
    QByteArray uri = QUrl::fromLocalFile(self->m_playlist[toQueue])
                         .toString().toUtf8();
    g_object_set(playbin, "uri", uri.constData(), nullptr);
    self->m_aboutToFinishFired = true;
}

// Called from GStreamer streaming thread when a new PCM buffer is ready.
GstFlowReturn GstPlayer::newSample(GstElement *appsink, gpointer data)
{
    GstPlayer *self = static_cast<GstPlayer*>(data);
    GstSample *sample = gst_app_sink_pull_sample(GST_APP_SINK(appsink));
    if (!sample) return GST_FLOW_OK;

    GstBuffer *buffer = gst_sample_get_buffer(sample);
    GstMapInfo map;
    if (gst_buffer_map(buffer, &map, GST_MAP_READ)) {
        int sampleCount = map.size / sizeof(float);
        {
            QMutexLocker locker(&self->m_pcmMutex);
            self->m_latestPcm.resize(sampleCount);
            memcpy(self->m_latestPcm.data(), map.data, map.size);
        }
        gst_buffer_unmap(buffer, &map);
    }
    gst_sample_unref(sample);
    return GST_FLOW_OK;
}

// Called from the GStreamer bus watch (main thread via g_main_loop, or
// Qt's GLib integration). We use QTimer::singleShot to safely bounce
// any UI updates back to the Qt main thread.
gboolean GstPlayer::busCallback(GstBus *, GstMessage *msg, gpointer data)
{
    GstPlayer *self = static_cast<GstPlayer*>(data);

    switch (GST_MESSAGE_TYPE(msg)) {
    case GST_MESSAGE_EOS:
        QMetaObject::invokeMethod(self, [self]{
            if (self->m_nextIndex < 0)
                emit self->playingChanged(false);
        }, Qt::QueuedConnection);
        break;

    case GST_MESSAGE_ASYNC_DONE:
        QMetaObject::invokeMethod(self, [self]{
            if (self->m_stateWatchdog) self->m_stateWatchdog->stop();
            gint64 dur = 0;
            gboolean durOk = gst_element_query_duration(self->m_playbin, GST_FORMAT_TIME, &dur);
            qDebug() << "GstPlayer: ASYNC_DONE — duration query:"
                     << (durOk ? "OK" : "FAILED")
                     << dur / GST_MSECOND << "ms";
            emit self->durationChanged(self->duration());
        }, Qt::QueuedConnection);
        break;

    case GST_MESSAGE_DURATION_CHANGED:
        QMetaObject::invokeMethod(self, [self]{
            emit self->durationChanged(self->duration());
        }, Qt::QueuedConnection);
        break;

    case GST_MESSAGE_ERROR: {
        GError *err = nullptr;
        gchar  *dbg = nullptr;
        gst_message_parse_error(msg, &err, &dbg);
        qWarning() << "GStreamer error:" << err->message << dbg;
        g_error_free(err);
        g_free(dbg);
        break;
    }
    case GST_MESSAGE_WARNING: {
        GError *err = nullptr;
        gchar  *dbg = nullptr;
        gst_message_parse_warning(msg, &err, &dbg);
        qWarning() << "GStreamer warning:" << err->message << dbg;
        g_error_free(err);
        g_free(dbg);
        break;
    }
    case GST_MESSAGE_STREAM_START:
        QMetaObject::invokeMethod(self, [self]{
            if (self->m_nextIndex >= 0) {
                self->m_currentIndex = self->m_nextIndex;
                self->m_nextIndex    = -1;
                self->m_aboutToFinishFired = false;
                emit self->trackChanged(self->m_currentIndex);
            }
        }, Qt::QueuedConnection);
        break;
    default: break;
    }
    return TRUE;
}
void GstPlayer::setSpectrumRate(int hz)
{
    if (m_spectrumTimer && hz > 0)
        m_spectrumTimer->setInterval(1000 / hz);
}
