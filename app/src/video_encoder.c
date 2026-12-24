#include "video_encoder.h"

#include <assert.h>
#include <string.h>
#include <libavutil/opt.h>

#include "util/log.h"

#define SC_VIDEO_ENCODER_BITRATE 14000000

static AVCodecContext *
open_codec(const AVCodec *codec, struct sc_size size, unsigned fps,
           enum AVPixelFormat format) {
    AVCodecContext *ctx = avcodec_alloc_context3(codec);
    if (!ctx) {
        LOG_OOM();
        return NULL;
    }

    ctx->width = size.width;
    ctx->height = size.height;
    ctx->pix_fmt = format;
    ctx->time_base = (AVRational) {1, 1000000}; // timestamps in us
    ctx->framerate = (AVRational) {fps, 1};
    ctx->bit_rate = SC_VIDEO_ENCODER_BITRATE;
    ctx->gop_size = 2 * fps;
    ctx->max_b_frames = 0; // the recorder expects PTS == DTS
    ctx->color_range = AVCOL_RANGE_MPEG;
    ctx->colorspace = AVCOL_SPC_BT709;
    ctx->color_primaries = AVCOL_PRI_BT709;
    ctx->color_trc = AVCOL_TRC_BT709;
    // get the config packet separately
    ctx->flags |= AV_CODEC_FLAG_GLOBAL_HEADER;

    // Options of some encoders, ignored by the others
    av_opt_set(ctx->priv_data, "preset", "veryfast", 0); // x264
    av_opt_set(ctx->priv_data, "allow_sw", "1", 0); // VideoToolbox
    av_opt_set(ctx->priv_data, "realtime", "1", 0); // VideoToolbox

    if (avcodec_open2(ctx, codec, NULL) < 0 || !ctx->extradata_size) {
        avcodec_free_context(&ctx);
        return NULL;
    }
    return ctx;
}

// Find an encoder which works on this computer, by order of preference
static AVCodecContext *
find_codec(struct sc_size size, unsigned fps) {
    static const char *const names[] = {
        "h264_videotoolbox", "h264_mf", "libx264", "libopenh264",
    };
    static const enum AVPixelFormat formats[] = {
        AV_PIX_FMT_NV12, AV_PIX_FMT_YUV420P,
    };
    for (unsigned i = 0; i < ARRAY_LEN(names); ++i) {
        const AVCodec *codec = avcodec_find_encoder_by_name(names[i]);
        for (unsigned j = 0; codec && j < ARRAY_LEN(formats); ++j) {
            AVCodecContext *ctx = open_codec(codec, size, fps, formats[j]);
            if (ctx) {
                LOGD("Video encoder: %s", codec->name);
                return ctx;
            }
        }
    }
    return NULL;
}

static AVPacket *
create_config_packet(const AVCodecContext *ctx) {
    AVPacket *packet = av_packet_alloc();
    if (!packet || av_new_packet(packet, ctx->extradata_size)) {
        LOG_OOM();
        av_packet_free(&packet);
        return NULL;
    }
    memcpy(packet->data, ctx->extradata, ctx->extradata_size);
    packet->pts = AV_NOPTS_VALUE;
    packet->dts = AV_NOPTS_VALUE;
    return packet;
}

bool
sc_video_encoder_init(struct sc_video_encoder *encoder, struct sc_size size,
                      unsigned fps,
                      const struct sc_video_encoder_callbacks *cbs,
                      void *cbs_userdata) {
    // the chroma has half the resolution
    assert(!(size.width % 2) && !(size.height % 2));

    encoder->ctx = find_codec(size, fps);
    if (!encoder->ctx) {
        LOGE("No H.264 encoder available");
        return false;
    }

    encoder->frame = av_frame_alloc();
    encoder->packet = av_packet_alloc();
    encoder->config = create_config_packet(encoder->ctx);
    if (!encoder->frame || !encoder->packet || !encoder->config) {
        LOG_OOM();
        goto error;
    }

    if (!sc_mutex_init(&encoder->mutex)) {
        goto error;
    }
    if (!sc_cond_init(&encoder->cond)) {
        sc_mutex_destroy(&encoder->mutex);
        goto error;
    }

    encoder->size = size;
    encoder->count = 0;
    encoder->stopped = false;
    encoder->dropped = 0;
    assert(cbs && cbs->on_packet);
    encoder->cbs = cbs;
    encoder->cbs_userdata = cbs_userdata;
    return true;

error:
    av_packet_free(&encoder->config);
    av_packet_free(&encoder->packet);
    av_frame_free(&encoder->frame);
    avcodec_free_context(&encoder->ctx);
    return false;
}

// convert the image to the format of the encoder
static bool
fill_frame(struct sc_video_encoder *encoder, const SDL_Surface *image) {
    AVFrame *frame = encoder->frame;
    int w = encoder->size.width;
    int h = encoder->size.height;
    assert(image->w == w && image->h == h);

    av_frame_unref(frame);
    // The encoder may keep a reference to the previous buffer. SDL expects the
    // planes to be contiguous.
    frame->buf[0] = av_buffer_alloc(w * h * 3 / 2);
    if (!frame->buf[0]) {
        LOG_OOM();
        return false;
    }

    bool nv12 = encoder->ctx->pix_fmt == AV_PIX_FMT_NV12;
    frame->format = encoder->ctx->pix_fmt;
    frame->width = w;
    frame->height = h;
    frame->color_range = encoder->ctx->color_range;
    frame->colorspace = encoder->ctx->colorspace;
    frame->color_primaries = encoder->ctx->color_primaries;
    frame->color_trc = encoder->ctx->color_trc;
    frame->data[0] = frame->buf[0]->data;
    frame->linesize[0] = w;
    frame->data[1] = frame->data[0] + w * h;
    frame->linesize[1] = nv12 ? w : w / 2;
    if (!nv12) {
        frame->data[2] = frame->data[1] + w * h / 4;
        frame->linesize[2] = w / 2;
    }

    bool ok = SDL_ConvertPixelsAndColorspace(
            w, h, image->format, SDL_COLORSPACE_SRGB, 0, image->pixels,
            image->pitch, nv12 ? SDL_PIXELFORMAT_NV12 : SDL_PIXELFORMAT_IYUV,
            SDL_COLORSPACE_BT709_LIMITED, 0, frame->data[0], w);
    if (!ok) {
        LOGE("Could not convert the image: %s", SDL_GetError());
    }
    return ok;
}

// send a frame (or NULL to flush), and forward the resulting packets
static bool
encode(struct sc_video_encoder *encoder, const AVFrame *frame) {
    int ret = avcodec_send_frame(encoder->ctx, frame);
    if (ret < 0) {
        LOGE("Could not encode the video: %d", ret);
        return false;
    }

    while (!(ret = avcodec_receive_packet(encoder->ctx, encoder->packet))) {
        encoder->cbs->on_packet(encoder, encoder->packet,
                                encoder->cbs_userdata);
        av_packet_unref(encoder->packet);
    }
    return ret == AVERROR(EAGAIN) || ret == AVERROR_EOF;
}

static int
run_video_encoder(void *data) {
    struct sc_video_encoder *encoder = data;

    // the images are lost if they are not encoded in time
    bool ok = sc_thread_set_priority(SC_THREAD_PRIORITY_HIGH);
    (void) ok; // We don't care if it worked

    ok = true;

    for (;;) {
        sc_mutex_lock(&encoder->mutex);
        while (!encoder->stopped && !encoder->count) {
            sc_cond_wait(&encoder->cond, &encoder->mutex);
        }
        if (!encoder->count) {
            // stopped, and nothing is pending
            sc_mutex_unlock(&encoder->mutex);
            break;
        }
        SDL_Surface *image = encoder->queue[0].image;
        sc_tick pts = encoder->queue[0].pts;
        --encoder->count;
        memmove(&encoder->queue[0], &encoder->queue[1],
                encoder->count * sizeof(encoder->queue[0]));
        sc_mutex_unlock(&encoder->mutex);

        // on error, continue to consume the images
        if (ok) {
            ok = fill_frame(encoder, image);
            if (ok) {
                encoder->frame->pts = SC_TICK_TO_US(pts);
                ok = encode(encoder, encoder->frame);
            }
        }
        SDL_DestroySurface(image);
    }

    if (ok) {
        encode(encoder, NULL);
    }
    return 0;
}

bool
sc_video_encoder_start(struct sc_video_encoder *encoder) {
    bool ok = sc_thread_create(&encoder->thread, run_video_encoder,
                               "wrappy-encoder", encoder);
    if (!ok) {
        LOGE("Could not start the encoder thread");
    }
    return ok;
}

bool
sc_video_encoder_is_ready(struct sc_video_encoder *encoder) {
    sc_mutex_lock(&encoder->mutex);
    bool ready = encoder->count < SC_VIDEO_ENCODER_QUEUE;
    sc_mutex_unlock(&encoder->mutex);
    if (!ready) {
        ++encoder->dropped;
    }
    return ready;
}

void
sc_video_encoder_push(struct sc_video_encoder *encoder, SDL_Surface *image,
                      sc_tick pts) {
    sc_mutex_lock(&encoder->mutex);
    bool accepted = !encoder->stopped
                 && encoder->count < SC_VIDEO_ENCODER_QUEUE;
    if (accepted) {
        encoder->queue[encoder->count].image = image;
        encoder->queue[encoder->count].pts = pts;
        ++encoder->count;
        sc_cond_signal(&encoder->cond);
    }
    sc_mutex_unlock(&encoder->mutex);

    if (!accepted) {
        SDL_DestroySurface(image);
    }
}

void
sc_video_encoder_finish(struct sc_video_encoder *encoder) {
    sc_mutex_lock(&encoder->mutex);
    encoder->stopped = true;
    sc_cond_signal(&encoder->cond);
    sc_mutex_unlock(&encoder->mutex);
    sc_thread_join(&encoder->thread, NULL);

    if (encoder->dropped) {
        LOGD("Video encoder: %u images dropped", encoder->dropped);
    }
}

void
sc_video_encoder_destroy(struct sc_video_encoder *encoder) {
    assert(!encoder->count);
    sc_cond_destroy(&encoder->cond);
    sc_mutex_destroy(&encoder->mutex);
    av_packet_free(&encoder->config);
    av_packet_free(&encoder->packet);
    av_frame_free(&encoder->frame);
    avcodec_free_context(&encoder->ctx);
}
