#include "leech/audio_output.h"

#include <pipewire/pipewire.h>
#include <spa/param/audio/format-utils.h>

#include <algorithm>
#include <cstring>
#include <stdexcept>
#include <string>

#include "common/log.h"

AudioOutput::AudioOutput(AudioBuffer& buffer) : buffer_(buffer) {
    pw_init(nullptr, nullptr);
    try {
        open();
    } catch (...) {
        close();
        throw;
    }
}

AudioOutput::~AudioOutput() { close(); }

void AudioOutput::close() {
    if (loop_) pw_thread_loop_stop(loop_);
    if (stream_) pw_stream_destroy(stream_);
    if (loop_) pw_thread_loop_destroy(loop_);
    pw_deinit();
}

void AudioOutput::open() {
    static const pw_stream_events kEvents = [] {
        pw_stream_events events{};
        events.version = PW_VERSION_STREAM_EVENTS;
        events.process = [](void* self) { static_cast<AudioOutput*>(self)->process(); };
        events.state_changed = [](void*, pw_stream_state, pw_stream_state state, const char* error) {
            if (state == PW_STREAM_STATE_ERROR) log_line("audio stopped: {}", error ? error : "unknown");
        };
        return events;
    }();

    loop_ = pw_thread_loop_new("leech-audio", nullptr);
    if (!loop_) throw std::runtime_error("cannot create the PipeWire loop");
    stream_ = pw_stream_new_simple(
        pw_thread_loop_get_loop(loop_), "leech",
        pw_properties_new(PW_KEY_MEDIA_TYPE, "Audio", PW_KEY_MEDIA_CATEGORY, "Playback",
                          PW_KEY_MEDIA_ROLE, "Game", PW_KEY_NODE_LATENCY, "256/48000", nullptr),
        &kEvents, this);
    if (!stream_) throw std::runtime_error("cannot create the PipeWire stream");

    spa_audio_info_raw info{};
    info.format = SPA_AUDIO_FORMAT_S16_LE;
    info.rate = proto::kAudioRate;
    info.channels = proto::kAudioChannels;
    info.position[0] = SPA_AUDIO_CHANNEL_FL;
    info.position[1] = SPA_AUDIO_CHANNEL_FR;
    uint8_t storage[1024];
    spa_pod_builder builder{};
    spa_pod_builder_init(&builder, storage, sizeof(storage));
    const spa_pod* params[] = {spa_format_audio_raw_build(&builder, SPA_PARAM_EnumFormat, &info)};

    const int error = pw_stream_connect(
        stream_, PW_DIRECTION_OUTPUT, PW_ID_ANY,
        static_cast<pw_stream_flags>(PW_STREAM_FLAG_AUTOCONNECT | PW_STREAM_FLAG_MAP_BUFFERS |
                                     PW_STREAM_FLAG_RT_PROCESS),
        params, 1);
    if (error < 0) throw std::runtime_error(std::string("PipeWire: ") + std::strerror(-error));
    if (pw_thread_loop_start(loop_) < 0) throw std::runtime_error("cannot start the PipeWire loop");
}

// Runs on PipeWire's realtime thread: no locks, no allocation, no logging.
void AudioOutput::process() {
    pw_buffer* buffer = pw_stream_dequeue_buffer(stream_);
    if (!buffer) return;
    spa_data& data = buffer->buffer->datas[0];
    if (data.data) {
        uint64_t count = data.maxsize / sizeof(StereoFrame);
        if (buffer->requested) count = std::min(count, buffer->requested);
        buffer_.pull({static_cast<StereoFrame*>(data.data), count});
        data.chunk->offset = 0;
        data.chunk->stride = sizeof(StereoFrame);
        data.chunk->size = static_cast<uint32_t>(count * sizeof(StereoFrame));
        // PipeWire's rate stretches the sound: above 1 it plays slower.
        pw_stream_set_rate(stream_, 1 / buffer_.rate());
    }
    pw_stream_queue_buffer(stream_, buffer);
}
