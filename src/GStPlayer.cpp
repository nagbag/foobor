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
    m_posTimer.start(50);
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
    g_object_set(m_appsink, "blocksize", (guint)(44100 / 60 * 2 * sizeof(float)), nullptr);
    g_object_set(m_appsink, "emit-signals", TRUE, nullptr);
    // sync=TRUE (default): appsink waits for the pipeline clock before consuming
    // each buffer, keeping the spectrum in sync with what pulsesink is playing.
    // Safe now because mainConvert/mainResample ensures pulsesink always starts
    // and advances the clock — the original deadlock on FFmpeg-muxed FLAC was
    // caused by pulsesink stalling without those elements, which prevented the
    // clock from ever advancing.
    g_signal_connect(m_appsink, "new-sample", G_CALLBACK(newSample), this);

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
    m_userVolume          = gst_element_factory_make("volume", "user_volume");
    m_userVolumeSpec      = gst_element_factory_make("volume", "user_volume_spec");
    GstElement *queue2    = gst_element_factory_make("queue",          "q_spectrum");

    g_object_set(queue2, "max-size-time",    (guint64)0, nullptr);
    g_object_set(queue2, "max-size-buffers", (guint)8,   nullptr);
    g_object_set(queue2, "max-size-bytes",   (guint)0,   nullptr);
    // Time-based limit rather than buffer-count: lets the decoder run up to 5s
    // ahead without blocking the tee's streaming thread. sync=TRUE on the appsink
    // then consumes each audiobuffersplit chunk exactly when the pipeline clock
    // reaches its timestamp, keeping the spectrum locked to playback.
    // Buffer-count=1 caused a deadlock on FFmpeg-muxed FLAC: the decoder burst
    // filled queue2 before the clock could drain it, blocking the streaming
    // thread, stalling pulsesink, and freezing the clock — a circular stall.

    GstElement *convert   = gst_element_factory_make("audioconvert",   "conv");
    GstElement *resample  = gst_element_factory_make("audioresample",   "resamp");
    m_split = gst_element_factory_make("audiobuffersplit","split");
    gst_util_set_object_arg(G_OBJECT(m_split), "output-buffer-duration", "1/60");

    GstElement *bin = gst_bin_new("audio_bin");
    gst_bin_add_many(GST_BIN(bin),
                     m_rgVolume, tee, queue1, mainConvert, mainResample,
                     m_userVolume, audioSink,
                     queue2, m_userVolumeSpec, convert, resample, m_split, m_appsink, nullptr);

    // rg_volume → tee: ReplayGain is applied once, right here, before the
    // signal splits — so the real audio output and the spectrum tap below
    // always see an identical, RG-adjusted signal. Deliberately a separate
    // element from playbin's own "volume" property (still used for the
    // user volume slider) so the two stay independently controllable.
    gst_element_link(m_rgVolume, tee);

    // tee → queue1 → autoaudiosink
    gst_element_link(tee,          queue1);
    gst_element_link(queue1,       mainConvert);
    gst_element_link(mainConvert,  mainResample);
    gst_element_link(mainResample, m_userVolume);
    gst_element_link(m_userVolume, audioSink);

    // tee → queue2 → audioconvert → audioresample → appsink
    gst_element_link(tee,     queue2);
    gst_element_link(queue2,  m_userVolumeSpec);
    gst_element_link(m_userVolumeSpec, convert);
    gst_element_link(convert, resample);
    gst_element_link(resample, m_split);
    gst_element_link(m_split,    m_appsink);


    // Ghost pad so playbin can connect to the bin — now sourced from
    // rg_volume's sink pad (the new entry point) rather than tee's.
    GstPad *rgVolumeSinkPad = gst_element_get_static_pad(m_rgVolume, "sink");
    gst_element_add_pad(bin, gst_ghost_pad_new("sink", rgVolumeSinkPad));
    gst_object_unref(rgVolumeSinkPad);

    g_object_set(m_playbin, "audio-sink", bin, nullptr);

    applyVolume();

    // Connect about-to-finish for gapless
    m_atfSignal = g_signal_connect(m_playbin, "about-to-finish",
                                   G_CALLBACK(aboutToFinish), this);

    // Watch the bus. gst_bus_add_watch() only fires if the default GLib main
    // context is iterated — true for Qt on Linux (QEventDispatcherGlib) but NOT
    // on macOS, where Qt uses its own Cocoa dispatcher and the watch would
    // never be called (no EOS/STREAM_START/duration events). A sync handler is
    // called straight from the posting thread, needs no main loop, and
    // busCallback() already only bounces work to the Qt thread via
    // QueuedConnection.
    GstBus *bus = gst_element_get_bus(m_playbin);
    gst_bus_set_sync_handler(bus, busSyncHandler, this, nullptr);
    gst_object_unref(bus);
}

void GstPlayer::teardownPipeline()
{
    m_posTimer.stop();
    if (m_playbin) {
        GstBus *bus = gst_element_get_bus(m_playbin);
        gst_bus_set_sync_handler(bus, nullptr, nullptr, nullptr);
        gst_object_unref(bus);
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

void GstPlayer::loadIndex(int index)
{
    if (index < 0 || index >= m_playlist.size()) return;
    m_currentIndex = index;
    m_aboutToFinishFired = false;
    loadCurrent();   // sets state to READY, sets the URI — same as playIndex()
    if (m_playbin)
        gst_element_set_state(m_playbin, GST_STATE_PAUSED);   // preroll for duration/position queries, but don't start audio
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
    gst_element_set_state(m_playbin, GST_STATE_READY);
    QByteArray uri = QUrl::fromLocalFile(m_playlist[m_currentIndex])
                         .toString().toUtf8();
    g_object_set(m_playbin, "uri", uri.constData(), nullptr);
}

// ---------------------------------------------------------------------------
void GstPlayer::play()
{
    if (m_playbin) {
        gst_element_set_state(m_playbin, GST_STATE_PLAYING);
        emit playingChanged(true);
    }
}

void GstPlayer::pause()
{
    if (m_playbin) {
        gst_element_set_state(m_playbin, GST_STATE_PAUSED);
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
    // We own the volume now. Reading it back from playbin's "volume" property
    // returned 1.0 (= 100%) after a track change on macOS, which made the
    // slider jump to max.
    return m_userVolumePercent;
}

void GstPlayer::setReplayGainFactor(double linearFactor)
{
    m_rgFactor = linearFactor;
    if (m_rgVolume)
        g_object_set(m_rgVolume, "volume", linearFactor, nullptr);
}


void GstPlayer::applyVolume()
{
    double linear = std::pow(m_userVolumePercent / 100.0, 3.0);
    if (m_userVolume)     g_object_set(m_userVolume,     "volume", linear, nullptr);
    if (m_userVolumeSpec) g_object_set(m_userVolumeSpec, "volume", linear, nullptr);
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

// Called from the GStreamer bus watch (main thread via g_main_loop, or
// Qt's GLib integration). We use QTimer::singleShot to safely bounce
// any UI updates back to the Qt main thread.
GstBusSyncReply GstPlayer::busSyncHandler(GstBus *bus, GstMessage *msg, gpointer data)
{
    busCallback(bus, msg, data);
    return GST_BUS_DROP;   // we've handled it; the bus unrefs the message
}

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

    case GST_MESSAGE_DURATION_CHANGED:
    case GST_MESSAGE_ASYNC_DONE:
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
    if (!m_split || hz < 1) return;
    QString frac = QString("1/%1").arg(hz);
    gst_util_set_object_arg(G_OBJECT(m_split), "output-buffer-duration",
                            frac.toUtf8().constData());
}
GstFlowReturn GstPlayer::newSample(GstElement *appsink, gpointer data)
{
    GstPlayer *self = static_cast<GstPlayer*>(data);
    GstSample *sample = gst_app_sink_pull_sample(GST_APP_SINK(appsink));
    if (!sample) return GST_FLOW_OK;

    GstBuffer *buffer = gst_sample_get_buffer(sample);
    GstMapInfo map;
    if (gst_buffer_map(buffer, &map, GST_MAP_READ)) {
        int sampleCount = map.size / sizeof(float);
        QVector<float> pcm(
            reinterpret_cast<const float*>(map.data),
            reinterpret_cast<const float*>(map.data) + sampleCount);
        gst_buffer_unmap(buffer, &map);
        emit self->pcmAvailable(pcm, 2);
    }
    gst_sample_unref(sample);
    return GST_FLOW_OK;
}
