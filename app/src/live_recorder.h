#ifndef SC_LIVE_RECORDER_H
#define SC_LIVE_RECORDER_H

#include "common.h"

#include <stdbool.h>
#include <libavcodec/avcodec.h>

#include "recorder.h"
#include "trait/packet_sink.h"
#include "util/thread.h"

// A recorder which can be started and stopped at any time while mirroring
//
// Its packet sinks are always plugged to the demuxers. They remember what is
// necessary to decode the streams, and forward the packets to a sc_recorder,
// created for each recording.

struct sc_live_recorder_stream {
    AVCodecParameters *params; // NULL if the stream is not open
    AVPacket *config; // the last config packet, or NULL
};

struct sc_live_recorder {
    struct sc_packet_sink video_packet_sink;
    struct sc_packet_sink audio_packet_sink;

    sc_mutex mutex;
    struct sc_live_recorder_stream video;
    struct sc_live_recorder_stream audio;

    bool forwarding; // the packets must be sent to the recorder
    bool with_audio; // the current recording has an audio stream
    bool key_frame_received; // since the start of the recording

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

// Request to complete the file (asynchronous)
void
sc_live_recorder_stop(struct sc_live_recorder *lr);

// Wait for the file to be complete, to be ready for another recording
void
sc_live_recorder_finish(struct sc_live_recorder *lr);

#endif
