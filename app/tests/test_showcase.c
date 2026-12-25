#include "common.h"

#include <assert.h>
#include <math.h>
#include <string.h>
#include <SDL3/SDL.h>
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>

#include "live_recorder.h"
#include "showcase.h"
#include "video_encoder.h"

#define FILENAME "test_showcase.mp4"
#define FRAMES 60

static void test_motion(void) {
    for (int i = 0; i < SC_SHOWCASE_MOTION_COUNT; ++i) {
        // the video starts by the view of the user
        float yaw, pitch;
        sc_showcase_get_motion(i, 0, &yaw, &pitch);
        assert(fabsf(yaw) < 0.001f && fabsf(pitch) < 0.001f);

        // without jumps, except by whole turns
        for (int t = 16; t < 60000; t += 16) {
            float next_yaw, next_pitch;
            sc_showcase_get_motion(i, t, &next_yaw, &next_pitch);
            assert(fabsf(remainderf(next_yaw - yaw, 6.2831853f)) < 0.03f);
            assert(fabsf(next_pitch - pitch) < 0.03f);
            yaw = next_yaw;
            pitch = next_pitch;
        }
    }
}

static void test_image_background(void) {
    SDL_Surface *canvas = SDL_CreateSurface(100, 100, SDL_PIXELFORMAT_RGBA32);
    assert(canvas);
    SDL_Renderer *renderer = SDL_CreateSoftwareRenderer(canvas);
    assert(renderer);
    SDL_Surface *image = SDL_CreateSurface(200, 100, SDL_PIXELFORMAT_RGBA32);
    assert(image);
    SDL_FillSurfaceRect(image, NULL, SDL_MapSurfaceRGB(image, 25, 150, 210));
    SDL_Texture *background = SDL_CreateTextureFromSurface(renderer, image);
    assert(background);
    SDL_DestroySurface(image);

    struct sc_phone3d phone;
    sc_phone3d_init(&phone);
    sc_phone3d_set_model(&phone, &sc_phone3d_models[0]);
    struct sc_showcase showcase;
    sc_showcase_init(&showcase);
    struct sc_showcase_config config = {
        .shape = SC_SHOWCASE_SHAPE_SQUARE,
        .motion = SC_SHOWCASE_MOTION_STILL,
        .background = SC_SHOWCASE_BACKGROUND_IMAGE,
    };
    struct sc_showcase_touch touch = {0};
    struct sc_size size = {100, 100};
    struct sc_size content = {1080, 2400};
    bool ok = sc_showcase_render(&showcase, renderer, size, &config, &touch,
                                 0, 0, &phone, content, NULL, NULL,
                                 SC_ORIENTATION_0, background);
    assert(ok);
    ok = SDL_SetRenderTarget(renderer, showcase.target);
    assert(ok);
    SDL_Surface *pixels = SDL_RenderReadPixels(renderer, NULL);
    assert(pixels);
    Uint8 r, g, b, a;
    assert(SDL_ReadSurfacePixel(pixels, 0, 0, &r, &g, &b, &a));
    assert(r == 25 && g == 150 && b == 210);
    SDL_DestroySurface(pixels);
    SDL_SetRenderTarget(renderer, NULL);
    sc_showcase_destroy(&showcase);
    sc_phone3d_destroy(&phone);
    SDL_DestroyTexture(background);
    SDL_DestroyRenderer(renderer);
    SDL_DestroySurface(canvas);
}

static bool ended_success;

static void
on_ended(struct sc_live_recorder *lr, bool success, void *userdata) {
    (void) lr;
    (void) userdata;
    ended_success = success;
}

static void
on_packet(struct sc_video_encoder *encoder, const AVPacket *packet,
          void *userdata) {
    (void) encoder;
    sc_live_recorder_push_rendered(userdata, packet);
}

// decode the file, and return the number of images
static int
decode(uint8_t *first_luma, uint8_t *last_luma, int64_t *duration) {
    AVFormatContext *ctx = NULL;
    int r = avformat_open_input(&ctx, FILENAME, NULL, NULL);
    assert(!r);
    r = avformat_find_stream_info(ctx, NULL);
    assert(r >= 0);
    assert(ctx->nb_streams == 1);
    *duration = ctx->duration;

    AVCodecParameters *params = ctx->streams[0]->codecpar;
    const AVCodec *codec = avcodec_find_decoder(params->codec_id);
    assert(codec);
    AVCodecContext *decoder = avcodec_alloc_context3(codec);
    assert(decoder);
    r = avcodec_parameters_to_context(decoder, params);
    assert(r >= 0);
    r = avcodec_open2(decoder, codec, NULL);
    assert(!r);

    AVPacket *packet = av_packet_alloc();
    AVFrame *frame = av_frame_alloc();
    assert(packet && frame);
    int count = 0;
    bool eof = false;
    while (!eof) {
        eof = av_read_frame(ctx, packet) < 0;
        r = avcodec_send_packet(decoder, eof ? NULL : packet);
        assert(!r);
        av_packet_unref(packet);
        while (!avcodec_receive_frame(decoder, frame)) {
            uint8_t luma = frame->data[0][0];
            if (!count) {
                *first_luma = luma;
            }
            *last_luma = luma;
            ++count;
        }
    }
    av_frame_free(&frame);
    av_packet_free(&packet);
    avcodec_free_context(&decoder);
    avformat_close_input(&ctx);
    return count;
}

static void test_record_rendered(void) {
    static const struct sc_live_recorder_callbacks lr_cbs = {
        .on_ended = on_ended,
    };
    struct sc_live_recorder lr;
    bool ok = sc_live_recorder_init(&lr, &lr_cbs, NULL);
    assert(ok);

    static const struct sc_video_encoder_callbacks cbs = {
        .on_packet = on_packet,
    };
    struct sc_video_encoder encoder;
    struct sc_size size = {640, 640};
    if (!sc_video_encoder_init(&encoder, size, 60, &cbs, &lr)) {
        // FFmpeg may be built without any H.264 encoder
        sc_live_recorder_destroy(&lr);
        return;
    }

    // the stream of the device, which must not be recorded
    AVCodecParameters *device = avcodec_parameters_alloc();
    assert(device);
    device->codec_type = AVMEDIA_TYPE_VIDEO;
    device->codec_id = AV_CODEC_ID_VP8;
    struct sc_packet_sink *sink = &lr.video_packet_sink;
    ok = sink->ops->open(sink, device, NULL);
    assert(ok);
    avcodec_parameters_free(&device);

    AVCodecParameters *params = avcodec_parameters_alloc();
    assert(params);
    int r = avcodec_parameters_from_context(params, encoder.ctx);
    assert(r >= 0);
    av_freep(&params->extradata);
    params->extradata_size = 0;

    ok = sc_video_encoder_start(&encoder);
    assert(ok);
    ok = sc_live_recorder_start_rendered(&lr, FILENAME, SC_RECORD_FORMAT_MP4,
                                         params, encoder.config, true);
    assert(ok);
    avcodec_parameters_free(&params);

    for (int i = 0; i < FRAMES; ++i) {
        SDL_Surface *image = SDL_CreateSurface(size.width, size.height,
                                               SDL_PIXELFORMAT_ARGB8888);
        assert(image);
        // from black to white
        Uint8 v = 255 * i / (FRAMES - 1);
        SDL_FillSurfaceRect(image, NULL, SDL_MapSurfaceRGB(image, v, v, v));
        while (!sc_video_encoder_is_ready(&encoder)) {
            SDL_Delay(1);
        }
        sc_video_encoder_push(&encoder, image,
                              5000000 + (int64_t) i * 1000000 / 60);
        if (i == FRAMES / 2) {
            // rotating the device does not end the recording
            struct sc_stream_session session = {
                .video = {.width = 64, .height = 32},
            };
            sink->ops->push_session(sink, &session);
        }
    }
    sc_video_encoder_finish(&encoder);
    sc_video_encoder_destroy(&encoder);
    sc_live_recorder_stop(&lr);
    sc_live_recorder_finish(&lr);
    assert(ended_success);

    uint8_t first, last;
    int64_t duration;
    int count = decode(&first, &last, &duration);
    assert(count == FRAMES);
    // limited range
    assert(first < 24);
    assert(last > 225);
    // 59 intervals at 60 fps, and an arbitrary duration for the last image
    assert(llabs(duration - 1083333) < 40000);

    sink->ops->close(sink);
    sc_live_recorder_destroy(&lr);
    SDL_RemovePath(FILENAME);
}

int main(int argc, char *argv[]) {
    (void) argc;
    (void) argv;

    test_motion();
    test_image_background();
    test_record_rendered();
    return 0;
}
