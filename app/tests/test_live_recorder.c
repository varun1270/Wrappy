#include "common.h"

#include <assert.h>
#include <string.h>
#include <SDL3/SDL.h>
#include <libavformat/avformat.h>

#include "live_recorder.h"

// The packets are not decoded, so their content does not matter: VP8 in Matroska
// is accepted without parsing.
#define FILENAME "test_live_recorder.mkv"

static bool ended_success;

static void
on_ended(struct sc_live_recorder *lr, bool success, void *userdata) {
    (void) lr;
    (void) userdata;
    ended_success = success;
}

static void
push(struct sc_packet_sink *sink, int64_t pts, bool key) {
    AVPacket *packet = av_packet_alloc();
    assert(packet);
    int r = av_new_packet(packet, 64);
    assert(!r);
    memset(packet->data, 0, 64);
    packet->pts = pts;
    packet->dts = pts;
    if (key) {
        packet->flags |= AV_PKT_FLAG_KEY;
    }
    // recording must never stop the stream
    enum sc_sink_result result = sink->ops->push(sink, packet);
    assert(result == SC_SINK_OK);
    av_packet_free(&packet);
}

static void
open_video(struct sc_live_recorder *lr) {
    AVCodecParameters *params = avcodec_parameters_alloc();
    assert(params);
    params->codec_type = AVMEDIA_TYPE_VIDEO;
    params->codec_id = AV_CODEC_ID_VP8;
    params->format = AV_PIX_FMT_YUV420P;
    params->width = 320;
    params->height = 640;
    bool ok = lr->video_packet_sink.ops->open(&lr->video_packet_sink, params,
                                              NULL);
    assert(ok);
    avcodec_parameters_free(&params);
}

static int
count_packets(int *width) {
    AVFormatContext *ctx = NULL;
    int r = avformat_open_input(&ctx, FILENAME, NULL, NULL);
    assert(!r);
    assert(ctx->nb_streams == 1);
    *width = ctx->streams[0]->codecpar->width;

    AVPacket *packet = av_packet_alloc();
    assert(packet);
    int count = 0;
    while (av_read_frame(ctx, packet) >= 0) {
        if (!count) {
            // the file starts by a key frame, at the origin
            assert(packet->flags & AV_PKT_FLAG_KEY);
            assert(packet->pts == 0);
        }
        ++count;
        av_packet_unref(packet);
    }
    av_packet_free(&packet);
    avformat_close_input(&ctx);
    return count;
}

static void test_record_twice(void) {
    static const struct sc_live_recorder_callbacks cbs = {
        .on_ended = on_ended,
    };
    struct sc_live_recorder lr;
    bool ok = sc_live_recorder_init(&lr, &cbs, NULL);
    assert(ok);
    struct sc_packet_sink *sink = &lr.video_packet_sink;

    // the stream is not open yet
    assert(!sc_live_recorder_start(&lr, FILENAME, SC_RECORD_FORMAT_MKV, true));

    open_video(&lr);
    push(sink, 1000000, true); // not recorded

    // requesting the sound is not an error if there is none
    ok = sc_live_recorder_start(&lr, FILENAME, SC_RECORD_FORMAT_MKV, true);
    assert(ok);
    push(sink, 2000000, false); // ignored, not decodable
    push(sink, 2100000, true);
    push(sink, 2200000, false);
    push(sink, 2300000, false);
    sc_live_recorder_stop(&lr);
    push(sink, 2400000, false); // not recorded
    sc_live_recorder_finish(&lr);
    assert(ended_success);
    int width;
    assert(count_packets(&width) == 3);
    assert(width == 320);

    // the device has been rotated
    struct sc_stream_session session = {
        .video = {.width = 640, .height = 320},
    };
    sink->ops->push_session(sink, &session);

    ok = sc_live_recorder_start(&lr, FILENAME, SC_RECORD_FORMAT_MKV, false);
    assert(ok);
    push(sink, 5000000, true);
    push(sink, 5100000, false);
    // a new session of the same size does not end the recording
    sink->ops->push_session(sink, &session);
    push(sink, 5200000, true);
    // but another size does
    session.video.width = 320;
    session.video.height = 640;
    sink->ops->push_session(sink, &session);
    push(sink, 5300000, true); // not recorded
    sc_live_recorder_finish(&lr);
    assert(ended_success);
    assert(count_packets(&width) == 3);
    assert(width == 640);

    ok = sc_live_recorder_start(&lr, FILENAME, SC_RECORD_FORMAT_MKV, false);
    assert(ok);
    push(sink, 6000000, true);
    push(sink, 6100000, false);
    // the device is disconnected
    sink->ops->close(sink);
    sc_live_recorder_finish(&lr);
    assert(ended_success);
    assert(count_packets(&width) == 2);
    assert(width == 320);

    sc_live_recorder_destroy(&lr);
    SDL_RemovePath(FILENAME);
}

static void test_stop_without_key_frame(void) {
    static const struct sc_live_recorder_callbacks cbs = {
        .on_ended = on_ended,
    };
    struct sc_live_recorder lr;
    bool ok = sc_live_recorder_init(&lr, &cbs, NULL);
    assert(ok);
    open_video(&lr);
    ok = sc_live_recorder_start(&lr, FILENAME, SC_RECORD_FORMAT_MKV, false);
    assert(ok);
    sc_live_recorder_stop(&lr);
    sc_live_recorder_finish(&lr);
    assert(!ended_success);

    lr.video_packet_sink.ops->close(&lr.video_packet_sink);
    sc_live_recorder_destroy(&lr);
    SDL_RemovePath(FILENAME);
}

static void test_replay(void) {
    static const struct sc_live_recorder_callbacks cbs = {
        .on_ended = on_ended,
    };
    struct sc_live_recorder lr;
    bool ok = sc_live_recorder_init(&lr, &cbs, NULL);
    assert(ok);
    struct sc_packet_sink *sink = &lr.video_packet_sink;
    enum sc_record_format format = SC_RECORD_FORMAT_MKV;

    open_video(&lr);
    push(sink, 1000000, false); // not decodable
    assert(!sc_live_recorder_save_replay(&lr, FILENAME, format, true));

    // one packet per second, one key frame every 10 seconds
    for (int i = 0; i <= 45; ++i) {
        push(sink, 2000000 + i * 1000000, i % 10 == 0);
    }
    // from the last key frame before the 30 last seconds
    ok = sc_live_recorder_save_replay(&lr, FILENAME, format, true);
    assert(ok);
    int width;
    assert(count_packets(&width) == 36); // from 10 to 45

    // the packets are kept, and a recording may be in progress
    ok = sc_live_recorder_start(&lr, "test_live_recorder2.mkv", format, false);
    assert(ok);
    push(sink, 50000000, true);
    ok = sc_live_recorder_save_replay(&lr, FILENAME, format, true);
    assert(ok);
    assert(count_packets(&width) == 37); // the key frame at 12s is kept
    sc_live_recorder_stop(&lr);
    sc_live_recorder_finish(&lr);
    assert(ended_success);
    SDL_RemovePath("test_live_recorder2.mkv");

    // the previous images do not have the same size
    struct sc_stream_session session = {
        .video = {.width = 640, .height = 320},
    };
    sink->ops->push_session(sink, &session);
    assert(!sc_live_recorder_save_replay(&lr, FILENAME, format, true));
    push(sink, 51000000, true);
    push(sink, 52000000, false);
    ok = sc_live_recorder_save_replay(&lr, FILENAME, format, true);
    assert(ok);
    assert(count_packets(&width) == 2);
    assert(width == 640);

    sink->ops->close(sink);
    sc_live_recorder_destroy(&lr);
    SDL_RemovePath(FILENAME);
}

int main(int argc, char *argv[]) {
    (void) argc;
    (void) argv;

    test_record_twice();
    test_stop_without_key_frame();
    test_replay();
    return 0;
}
