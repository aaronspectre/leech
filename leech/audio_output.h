// Plays an AudioBuffer through PipeWire.
#pragma once

#include "leech/audio_buffer.h"

struct pw_stream;
struct pw_thread_loop;

class AudioOutput {
public:
    // buffer must outlive this. Throws if PipeWire is not running.
    explicit AudioOutput(AudioBuffer& buffer);
    ~AudioOutput();
    AudioOutput(const AudioOutput&) = delete;
    AudioOutput& operator=(const AudioOutput&) = delete;

private:
    void open();
    void close();
    void process();

    AudioBuffer& buffer_;
    pw_thread_loop* loop_ = nullptr;
    pw_stream* stream_ = nullptr;
};
