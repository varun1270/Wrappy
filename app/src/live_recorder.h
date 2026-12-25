#ifndef SC_LIVE_RECORDER_H
#define SC_LIVE_RECORDER_H

#include "common.h"

#include <stdbool.h>
#include <libavcodec/avcodec.h>

#include "recorder.h"
#include "trait/packet_sink.h"
#include "util/thread.h"
#include "util/tick.h"
#include "util/vecdeque.h"

// A recorder which can be started and stopped at any time while mirroring
//
// Its packet sinks are always plugged to the demuxers. They remember what is
// necessary to decode the streams, and forward the packets to a sc_recorder,
// created for each recording.

struct sc_live_recorder_stream {
    AVCodecParameters *params; // NULL if the stream is not open
    AVPacket *config; // the last config packet, or NULL
};

// a packet kept in memory
struct sc_replay_packet {
    AVPacket *packet;
    bool video;
};

struct sc_replay_queue SC_VECDEQUE(struct sc_replay_packet);

struct sc_live_recorder {
    struct sc_packet_sink video_packet_sink;
    struct sc_packet_sink audio_packet_sink;

    sc_mutex mutex;
    struct sc_live_recorder_stream video;
    struct sc_live_recorder_stream audio;

    bool forwarding; // the packets must be sent to the recorder
    bool with_audio; // the current recording has an audio stream
    bool key_frame_received; // since the start of the recording
    // the video is not the one of the device, see
    // sc_live_recorder_start_rendered()
    bool rendered;
    // from the clock of the device to the one of the computer
    sc_tick audio_offset;
    sc_tick audio_offset_at; // 0 if unknown

    // the last packets, starting by a video key frame
    struct sc_replay_queue replay;
    size_t replay_size; // in bytes

    // only accessed from the main thread
    bool active; // the recorder is initialized
    struct sc_recorder recorder;

    const struct sc_live_recorder_callbacks *cbs;
    void *cbs_userdata;
};

struct sc_live_recorder_callbacks {
    // Called from the recorder thread once the file is complete. The main
    // thread must then call sc_live_recorder_finish().
    void (*on_ended)(struct sc_live_recorder *lr, bool success, void *userdata);
};

bool
sc_live_recorder_init(struct sc_live_recorder *lr,
                      const struct sc_live_recorder_callbacks *cbs,
                      void *cbs_userdata);

// Must be called once the demuxers are joined
void
sc_live_recorder_destroy(struct sc_live_recorder *lr);

// Start recording to a new file, from the next key frame
//
// The caller should request the device to send one immediately.
//
// The recording ends by itself if the size of the video changes.
bool
sc_live_recorder_start(struct sc_live_recorder *lr, const char *filename,
                       enum sc_record_format format, bool audio);

// Start recording a video encoded by the caller instead of the one of the device
//
// The config packet contains what is necessary to decode the stream. The sound
// is still the one of the device.
bool
sc_live_recorder_start_rendered(struct sc_live_recorder *lr,
                                const char *filename,
                                enum sc_record_format format,
                                const AVCodecParameters *params,
                                const AVPacket *config, bool audio);

// Provide a packet of this video (from any thread)
//
// Its timestamp is given by the clock of the computer (sc_tick_now()), in
// microseconds.
void
sc_live_recorder_push_rendered(struct sc_live_recorder *lr,
                               const AVPacket *packet);

// Write what has been received during the last SC_REPLAY_DURATION to a new file
//
// The packets are always kept in memory, so it works at any time, even while
// recording. The file may start a few seconds earlier, on a key frame. It is
// complete when the function returns.
#define SC_REPLAY_DURATION SC_TICK_FROM_SEC(30)
bool
sc_live_recorder_save_replay(struct sc_live_recorder *lr, const char *filename,
                             enum sc_record_format format, bool audio);

// Request to complete the file (asynchronous)
void
sc_live_recorder_stop(struct sc_live_recorder *lr);

// Wait for the file to be complete, to be ready for another recording
void
sc_live_recorder_finish(struct sc_live_recorder *lr);

#endif
