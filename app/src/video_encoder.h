#ifndef SC_VIDEO_ENCODER_H
#define SC_VIDEO_ENCODER_H

#include "common.h"

#include <stdbool.h>
#include <SDL3/SDL.h>
#include <libavcodec/avcodec.h>

#include "coords.h"
#include "util/thread.h"
#include "util/tick.h"

// Encode images to H.264, in a separate thread

// the images waiting to be encoded, more are dropped
#define SC_VIDEO_ENCODER_QUEUE 4

struct sc_video_encoder {
    AVCodecContext *ctx;
    AVFrame *frame;
    AVPacket *packet;
    AVPacket *config; // the config packet (SPS and PPS)
    struct sc_size size;

    sc_thread thread;
    sc_mutex mutex;
    sc_cond cond;
    struct {
        SDL_Surface *image;
        sc_tick pts;
    } queue[SC_VIDEO_ENCODER_QUEUE];
    unsigned count;
    bool stopped;
    unsigned dropped; // only accessed by the thread pushing the images

    const struct sc_video_encoder_callbacks *cbs;
    void *cbs_userdata;
};

struct sc_video_encoder_callbacks {
    // Called from the encoder thread, the timestamps being the ones of the
    // images
    void (*on_packet)(struct sc_video_encoder *encoder, const AVPacket *packet,
                      void *userdata);
};

// Return false if there is no H.264 encoder available
bool
sc_video_encoder_init(struct sc_video_encoder *encoder, struct sc_size size,
                      unsigned fps,
                      const struct sc_video_encoder_callbacks *cbs,
                      void *cbs_userdata);

bool
sc_video_encoder_start(struct sc_video_encoder *encoder);

// Is there room for another image?
bool
sc_video_encoder_is_ready(struct sc_video_encoder *encoder);

// Encode an image of the expected size (the encoder takes ownership of it)
void
sc_video_encoder_push(struct sc_video_encoder *encoder, SDL_Surface *image,
                      sc_tick pts);

// Encode what is pending, and stop the thread
void
sc_video_encoder_finish(struct sc_video_encoder *encoder);

void
sc_video_encoder_destroy(struct sc_video_encoder *encoder);

#endif
