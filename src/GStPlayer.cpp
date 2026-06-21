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
    gst_app_sink_set_drop(GST_APP_SINK(m_appsink), TRUE);      // don't block
    gst_app_sink_set_max_buffers(GST_APP_SINK(m_appsink), 2);
    g_object_set(m_appsink, "blocksize", (guint)(44100 / 60 * 2 * sizeof(float)), nullptr);
    g_object_set(m_appsink, "emit-signals", TRUE, nullptr);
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
    GstElement *queue2    = gst_element_factory_make("queue",          "q_spectrum");

    g_object_set(queue2, "max-size-time",    (guint64)0, nullptr);
    g_object_set(queue2, "max-size-buffers", (guint)1,   nullptr);
    g_object_set(queue2, "max-size-bytes",   (guint)0,   nullptr);

    GstElement *convert   = gst_element_factory_make("audioconvert",   "conv");
    GstElement *resample  = gst_element_factory_make("audioresample",   "resamp");
    m_split = gst_element_factory_make("audiobuffersplit","split");
    gst_util_set_object_arg(G_OBJECT(m_split), "output-buffer-duration", "1/60");

    GstElement *bin = gst_bin_new("audio_bin");
    gst_bin_add_many(GST_BIN(bin),
                     m_rgVolume, tee, queue1, mainConvert, mainResample, audioSink,
                     queue2, convert, resample, m_split, m_appsink, nullptr);

    // rg_volume → tee: ReplayGain is applied once, right here, before the
    // signal splits — so the real audio output and the spectrum tap below
    // always see an identical, RG-adjusted signal. Deliberately a separate
    // element from playbin's own "volume" property (still used for the
    // user volume slider) so the two stay independently controllable.
    gst_element_link(m_rgVolume, tee);

    // tee → queue1 → audioconvert → audioresample → autoaudiosink
    // The convert/resample pair is required here because setting a custom
    // audio-sink on playbin disables playbin's own internal conversion
    // chain — decoded audio is handed to this bin exactly as the decoder
    // produced it, in whatever layout that file happened to come out in.
    // Without this, some files (whose decoded PCM layout doesn't match
    // what the real sink negotiates natively) silently stall pipeline
    // preroll: state reports PLAYING (since set_state() is async and we
    // don't block on it), but ASYNC_DONE/DURATION_CHANGED never arrives,
    // so progress stays frozen and there's no audio, with no bus error.
    gst_element_link(tee,         queue1);
    gst_element_link(queue1,      mainConvert);
    gst_element_link(mainConvert, mainResample);
    gst_element_link(mainResample, audioSink);

    // tee → queue2 → audioconvert → audioresample → appsink
    gst_element_link(tee,     queue2);
    gst_element_link(queue2,  convert);
    gst_element_link(convert, resample);
    gst_element_link(resample, m_split);
    gst_element_link(m_split,    m_appsink);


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
        int frameCount = map.size / (sizeof(float) * 2); // stereo float
        // Emit on the GStreamer thread — SpectrumAnalyzer must be thread-safe
        // (it only does math and emits a signal, which Qt queues cross-thread)
        emit self->pcmAvailable(reinterpret_cast<const float*>(map.data),
                                frameCount, 2);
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
    if (!m_split || hz < 1) return;
    QString frac = QString("1/%1").arg(hz);
    gst_util_set_object_arg(G_OBJECT(m_split), "output-buffer-duration", frac.toUtf8().constData());
}
