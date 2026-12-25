#include "live_recorder.h"

#include <assert.h>

#include "util/log.h"

/** Downcast packet sinks to live recorder */
#define DOWNCAST_VIDEO(SINK) \
    container_of(SINK, struct sc_live_recorder, video_packet_sink)
#define DOWNCAST_AUDIO(SINK) \
    container_of(SINK, struct sc_live_recorder, audio_packet_sink)

// do not use more memory, whatever the bit rate
#define REPLAY_MAX_SIZE (192 << 20)

// must be called with the mutex locked
static void
sc_live_recorder_drop_replay(struct sc_live_recorder *lr, size_t count) {
    while (count--) {
        struct sc_replay_packet item = sc_vecdeque_pop(&lr->replay);
        lr->replay_size -= item.packet->size;
        av_packet_free(&item.packet);
    }
}

static void
sc_live_recorder_clear_replay(struct sc_live_recorder *lr) {
    sc_live_recorder_drop_replay(lr, sc_vecdeque_size(&lr->replay));
    assert(!lr->replay_size);
}

// the item at this position in the queue
static const struct sc_replay_packet *
sc_live_recorder_get_replay(const struct sc_live_recorder *lr, size_t index) {
    size_t pos = (lr->replay.origin + index) % lr->replay.cap;
    return &lr->replay.data[pos];
}

// Keep the packet, and forget those which are too old. Must be called with the
// mutex locked.
static void
sc_live_recorder_keep(struct sc_live_recorder *lr, const AVPacket *packet,
                      bool video) {
    bool key = video && packet->flags & AV_PKT_FLAG_KEY;
    if (sc_vecdeque_is_empty(&lr->replay) && !key) {
        return; // not decodable
    }

    struct sc_replay_packet item = {
        .packet = av_packet_clone(packet), // only a reference to the data
        .video = video,
    };
    if (!item.packet || !sc_vecdeque_push(&lr->replay, item)) {
        LOG_OOM();
        av_packet_free(&item.packet);
        return;
    }
    lr->replay_size += packet->size;

    if (!key && lr->replay_size <= REPLAY_MAX_SIZE) {
        return; // nothing to forget until the next key frame
    }
    // restart from the last key frame which is old enough
    int64_t start = packet->pts - SC_TICK_TO_US(SC_REPLAY_DURATION);
    bool too_big = lr->replay_size > REPLAY_MAX_SIZE;
    size_t drop = 0;
    size_t count = sc_vecdeque_size(&lr->replay);
    for (size_t i = 1; i < count; ++i) {
        item = *sc_live_recorder_get_replay(lr, i);
        if (item.video && item.packet->flags & AV_PKT_FLAG_KEY) {
            if (item.packet->pts <= start) {
                drop = i;
            } else {
                if (too_big && !drop) {
                    drop = i;
                }
                break;
            }
        }
    }
    if (too_big && !drop) {
        drop = count;
    }
    sc_live_recorder_drop_replay(lr, drop);
}

static bool
sc_live_recorder_stream_open(struct sc_live_recorder *lr,
                             struct sc_live_recorder_stream *stream,
                             const AVCodecParameters *params) {
    AVCodecParameters *copy = avcodec_parameters_alloc();
    if (!copy) {
        LOG_OOM();
        return false;
    }
    if (avcodec_parameters_copy(copy, params) < 0) {
        avcodec_parameters_free(&copy);
        return false;
    }

    sc_mutex_lock(&lr->mutex);
    assert(!stream->params);
    stream->params = copy;
    sc_mutex_unlock(&lr->mutex);
    return true;
}

static void
sc_live_recorder_stream_close(struct sc_live_recorder *lr,
                              struct sc_live_recorder_stream *stream) {
    sc_mutex_lock(&lr->mutex);
    avcodec_parameters_free(&stream->params);
    av_packet_free(&stream->config);
    if (lr->forwarding) {
        // end of stream
        lr->forwarding = false;
        sc_recorder_stop(&lr->recorder);
    }
    sc_mutex_unlock(&lr->mutex);
}

// remember the config packets, which are only sent at the beginning
static void
sc_live_recorder_stream_track_config(struct sc_live_recorder_stream *stream,
                                     const AVPacket *packet) {
    if (packet->pts != AV_NOPTS_VALUE) {
        return;
    }

    AVPacket *config = av_packet_clone(packet);
    if (!config) {
        LOG_OOM();
        return;
    }
    av_packet_free(&stream->config);
    stream->config = config;
}

// must be called with the mutex locked
static void
sc_live_recorder_forward(struct sc_live_recorder *lr,
                         struct sc_packet_sink *sink, const AVPacket *packet) {
    enum sc_sink_result result = sink->ops->push(sink, packet);
    if (result != SC_SINK_OK) {
        // A failure to record must not stop mirroring. If the recorder is not
        // already stopped, stop it.
        lr->forwarding = false;
        sc_recorder_stop(&lr->recorder);
    }
}

static bool
sc_live_recorder_video_packet_sink_open(struct sc_packet_sink *sink,
                                      const AVCodecParameters *params,
                                      const struct sc_stream_session *session) {
    (void) session;
    struct sc_live_recorder *lr = DOWNCAST_VIDEO(sink);
    return sc_live_recorder_stream_open(lr, &lr->video, params);
}

static void
sc_live_recorder_video_packet_sink_close(struct sc_packet_sink *sink) {
    struct sc_live_recorder *lr = DOWNCAST_VIDEO(sink);
    sc_live_recorder_stream_close(lr, &lr->video);
}

static enum sc_sink_result
sc_live_recorder_video_packet_sink_push(struct sc_packet_sink *sink,
                                        const AVPacket *packet) {
    struct sc_live_recorder *lr = DOWNCAST_VIDEO(sink);

    sc_mutex_lock(&lr->mutex);
    sc_live_recorder_stream_track_config(&lr->video, packet);

    bool config = packet->pts == AV_NOPTS_VALUE;
    if (!config) {
        sc_live_recorder_keep(lr, packet, true);
    }
    if (lr->forwarding && !lr->rendered && !config) {
        struct sc_packet_sink *out = &lr->recorder.video_packet_sink;
        if (!lr->key_frame_received && packet->flags & AV_PKT_FLAG_KEY) {
            lr->key_frame_received = true;
            // the recorder expects the config packet first
            if (lr->video.config) {
                sc_live_recorder_forward(lr, out, lr->video.config);
            }
        }
        if (lr->forwarding && lr->key_frame_received) {
            sc_live_recorder_forward(lr, out, packet);
        }
    }
    sc_mutex_unlock(&lr->mutex);

    return SC_SINK_OK;
}

static enum sc_sink_result
sc_live_recorder_video_packet_sink_push_session(struct sc_packet_sink *sink,
                                      const struct sc_stream_session *session) {
    struct sc_live_recorder *lr = DOWNCAST_VIDEO(sink);

    sc_mutex_lock(&lr->mutex);
    AVCodecParameters *params = lr->video.params;
    int width = session->video.width;
    int height = session->video.height;
    if (lr->forwarding && !lr->rendered
            && (params->width != width || params->height != height)) {
        // many players do not support a file with several sizes
        lr->forwarding = false;
        sc_recorder_stop(&lr->recorder);
    }
    if (params->width != width || params->height != height) {
        sc_live_recorder_clear_replay(lr);
    }
    // the next recording will start with this size
    params->width = width;
    params->height = height;
    sc_mutex_unlock(&lr->mutex);

    return SC_SINK_OK;
}

static bool
sc_live_recorder_audio_packet_sink_open(struct sc_packet_sink *sink,
                                      const AVCodecParameters *params,
                                      const struct sc_stream_session *session) {
    (void) session;
    struct sc_live_recorder *lr = DOWNCAST_AUDIO(sink);
    return sc_live_recorder_stream_open(lr, &lr->audio, params);
}

static void
sc_live_recorder_audio_packet_sink_close(struct sc_packet_sink *sink) {
    struct sc_live_recorder *lr = DOWNCAST_AUDIO(sink);
    sc_live_recorder_stream_close(lr, &lr->audio);
}

// Estimate the difference between the clocks of the device and of the computer
//
// The packets which took the least time to come are the most accurate. The
// estimation slowly increases, in case the clocks do not run at the same speed.
static void
sc_live_recorder_track_audio_clock(struct sc_live_recorder *lr, int64_t pts) {
    sc_tick now = sc_tick_now();
    sc_tick offset = now - SC_TICK_FROM_US(pts);
    if (lr->audio_offset_at) {
        sc_tick drift = (now - lr->audio_offset_at) / 5000;
        offset = MIN(offset, lr->audio_offset + drift);
    }
    lr->audio_offset = offset;
    lr->audio_offset_at = now;
}

// must be called with the mutex locked
static void
sc_live_recorder_forward_audio(struct sc_live_recorder *lr,
                               const AVPacket *packet) {
    struct sc_packet_sink *sink = &lr->recorder.audio_packet_sink;
    if (!lr->rendered) {
        sc_live_recorder_forward(lr, sink, packet);
        return;
    }

    // use the same clock as the video
    AVPacket *copy = av_packet_clone(packet);
    if (!copy) {
        LOG_OOM();
        return;
    }
    copy->pts += SC_TICK_TO_US(lr->audio_offset);
    copy->dts = copy->pts;
    sc_live_recorder_forward(lr, sink, copy);
    av_packet_free(&copy);
}

static enum sc_sink_result
sc_live_recorder_audio_packet_sink_push(struct sc_packet_sink *sink,
                                        const AVPacket *packet) {
    struct sc_live_recorder *lr = DOWNCAST_AUDIO(sink);

    sc_mutex_lock(&lr->mutex);
    sc_live_recorder_stream_track_config(&lr->audio, packet);

    // the sound starts with the image
    bool config = packet->pts == AV_NOPTS_VALUE;
    if (!config) {
        sc_live_recorder_track_audio_clock(lr, packet->pts);
        sc_live_recorder_keep(lr, packet, false);
    }
    if (lr->forwarding && lr->with_audio && lr->key_frame_received && !config) {
        sc_live_recorder_forward_audio(lr, packet);
    }
    sc_mutex_unlock(&lr->mutex);

    return SC_SINK_OK;
}

static void
sc_live_recorder_on_recorder_ended(struct sc_recorder *recorder, bool success,
                                   void *userdata) {
    (void) recorder;
    struct sc_live_recorder *lr = userdata;
    lr->cbs->on_ended(lr, success, lr->cbs_userdata);
}

bool
sc_live_recorder_init(struct sc_live_recorder *lr,
                      const struct sc_live_recorder_callbacks *cbs,
                      void *cbs_userdata) {
    bool ok = sc_mutex_init(&lr->mutex);
    if (!ok) {
        return false;
    }

    lr->video.params = NULL;
    lr->video.config = NULL;
    lr->audio.params = NULL;
    lr->audio.config = NULL;
    lr->forwarding = false;
    lr->with_audio = false;
    lr->key_frame_received = false;
    lr->rendered = false;
    lr->audio_offset = 0;
    lr->audio_offset_at = 0;
    sc_vecdeque_init(&lr->replay);
    lr->replay_size = 0;
    lr->active = false;

    assert(cbs && cbs->on_ended);
    lr->cbs = cbs;
    lr->cbs_userdata = cbs_userdata;

    static const struct sc_packet_sink_ops video_ops = {
        .open = sc_live_recorder_video_packet_sink_open,
        .close = sc_live_recorder_video_packet_sink_close,
        .push = sc_live_recorder_video_packet_sink_push,
        .push_session = sc_live_recorder_video_packet_sink_push_session,
    };
    lr->video_packet_sink.ops = &video_ops;

    static const struct sc_packet_sink_ops audio_ops = {
        .open = sc_live_recorder_audio_packet_sink_open,
        .close = sc_live_recorder_audio_packet_sink_close,
        .push = sc_live_recorder_audio_packet_sink_push,
    };
    lr->audio_packet_sink.ops = &audio_ops;

    return true;
}

void
sc_live_recorder_destroy(struct sc_live_recorder *lr) {
    sc_live_recorder_stop(lr);
    sc_live_recorder_finish(lr);
    assert(!lr->video.params);
    assert(!lr->audio.params);
    sc_live_recorder_clear_replay(lr);
    sc_vecdeque_destroy(&lr->replay);
    sc_mutex_destroy(&lr->mutex);
}

// declare the streams, must be called with the mutex locked
static bool
sc_live_recorder_open_streams(struct sc_live_recorder *lr,
                              struct sc_recorder *recorder, bool with_audio,
                              const AVCodecParameters *video_params) {
    struct sc_packet_sink *video = &recorder->video_packet_sink;
    if (!video->ops->open(video, video_params, NULL)) {
        return false;
    }

    if (with_audio) {
        struct sc_packet_sink *audio = &recorder->audio_packet_sink;
        if (!audio->ops->open(audio, lr->audio.params, NULL)) {
            return false;
        }
        if (lr->audio.config
                && audio->ops->push(audio, lr->audio.config) != SC_SINK_OK) {
            return false;
        }
    }
    return true;
}

// params and config are NULL to record the video of the device
static bool
sc_live_recorder_start_video(struct sc_live_recorder *lr, const char *filename,
                             enum sc_record_format format,
                             const AVCodecParameters *params,
                             const AVPacket *config, bool audio) {
    assert(!lr->active);
    assert(!params == !config);

    sc_mutex_lock(&lr->mutex);
    if (!lr->video.params) {
        LOGW("Could not record: no video stream");
        goto error_unlock;
    }

    static const struct sc_recorder_callbacks cbs = {
        .on_ended = sc_live_recorder_on_recorder_ended,
    };
    // the device may have no audio to send
    lr->with_audio = audio && lr->audio.params;
    if (!sc_recorder_init(&lr->recorder, filename, format, true,
                          lr->with_audio, SC_ORIENTATION_0, &cbs, lr)) {
        goto error_unlock;
    }

    if (!sc_recorder_start(&lr->recorder)) {
        sc_recorder_destroy(&lr->recorder);
        goto error_unlock;
    }

    lr->active = true;
    lr->key_frame_received = false;
    lr->rendered = params;
    lr->forwarding =
        sc_live_recorder_open_streams(lr, &lr->recorder, lr->with_audio,
                                      params ? params : lr->video.params);
    if (lr->forwarding && config) {
        sc_live_recorder_forward(lr, &lr->recorder.video_packet_sink, config);
    }
    if (!lr->forwarding) {
        // on_ended() will be called with an error
        sc_recorder_stop(&lr->recorder);
    }
    sc_mutex_unlock(&lr->mutex);
    return true;

error_unlock:
    sc_mutex_unlock(&lr->mutex);
    return false;
}

bool
sc_live_recorder_start(struct sc_live_recorder *lr, const char *filename,
                       enum sc_record_format format, bool audio) {
    return sc_live_recorder_start_video(lr, filename, format, NULL, NULL,
                                        audio);
}

bool
sc_live_recorder_start_rendered(struct sc_live_recorder *lr,
                                const char *filename,
                                enum sc_record_format format,
                                const AVCodecParameters *params,
                                const AVPacket *config, bool audio) {
    assert(params && config);
    return sc_live_recorder_start_video(lr, filename, format, params, config,
                                        audio);
}

void
sc_live_recorder_push_rendered(struct sc_live_recorder *lr,
                               const AVPacket *packet) {
    sc_mutex_lock(&lr->mutex);
    if (lr->forwarding && lr->rendered) {
        lr->key_frame_received |= packet->flags & AV_PKT_FLAG_KEY;
        if (lr->key_frame_received) {
            sc_live_recorder_forward(lr, &lr->recorder.video_packet_sink,
                                     packet);
        }
    }
    sc_mutex_unlock(&lr->mutex);
}

static void
sc_live_recorder_on_replay_ended(struct sc_recorder *recorder, bool success,
                                 void *userdata) {
    (void) recorder;
    bool *result = userdata;
    *result = success;
}

bool
sc_live_recorder_save_replay(struct sc_live_recorder *lr, const char *filename,
                             enum sc_record_format format, bool audio) {
    static const struct sc_recorder_callbacks cbs = {
        .on_ended = sc_live_recorder_on_replay_ended,
    };
    bool success = false; // written by the thread of the recorder

    sc_mutex_lock(&lr->mutex);
    size_t count = sc_vecdeque_size(&lr->replay);
    if (!lr->video.params || !count) {
        LOGW("Nothing to replay");
        goto error_unlock;
    }

    // not all packets of a paused audio stream may have been received
    audio = audio && lr->audio.params;
    struct sc_recorder recorder;
    if (!sc_recorder_init(&recorder, filename, format, true, audio,
                          SC_ORIENTATION_0, &cbs, &success)) {
        goto error_unlock;
    }
    if (!sc_recorder_start(&recorder)) {
        sc_recorder_destroy(&recorder);
        goto error_unlock;
    }

    struct sc_packet_sink *video_sink = &recorder.video_packet_sink;
    struct sc_packet_sink *audio_sink = &recorder.audio_packet_sink;
    bool ok = sc_live_recorder_open_streams(lr, &recorder, audio,
                                            lr->video.params);
    if (ok && lr->video.config) {
        ok = video_sink->ops->push(video_sink, lr->video.config) == SC_SINK_OK;
    }
    int64_t start = sc_live_recorder_get_replay(lr, 0)->packet->pts;
    for (size_t i = 0; ok && i < count; ++i) {
        const struct sc_replay_packet *item =
            sc_live_recorder_get_replay(lr, i);
        if (item->video) {
            ok = video_sink->ops->push(video_sink, item->packet) == SC_SINK_OK;
        } else if (audio && item->packet->pts >= start) {
            ok = audio_sink->ops->push(audio_sink, item->packet) == SC_SINK_OK;
        }
    }
    sc_mutex_unlock(&lr->mutex);

    // write the packets already received
    sc_recorder_stop(&recorder);
    sc_recorder_join(&recorder);
    sc_recorder_destroy(&recorder);
    return ok && success;

error_unlock:
    sc_mutex_unlock(&lr->mutex);
    return false;
}

void
sc_live_recorder_stop(struct sc_live_recorder *lr) {
    if (!lr->active) {
        return;
    }

    sc_mutex_lock(&lr->mutex);
    lr->forwarding = false;
    sc_mutex_unlock(&lr->mutex);
    sc_recorder_stop(&lr->recorder);
}

void
sc_live_recorder_finish(struct sc_live_recorder *lr) {
    if (!lr->active) {
        return;
    }

    sc_recorder_join(&lr->recorder);

    // The recorder has ended by itself on error: it must not be used anymore
    sc_mutex_lock(&lr->mutex);
    lr->forwarding = false;
    sc_mutex_unlock(&lr->mutex);

    sc_recorder_destroy(&lr->recorder);
    lr->active = false;
}
