// The network + decode thread. See SPEC.md section 9.1.
#pragma once

#include <functional>
#include <string>
#include <thread>

#include "leech/audio_buffer.h"
#include "leech/control_channel.h"
#include "leech/decoder.h"
#include "leech/frame_mailbox.h"
#include "leech/net.h"
#include "leech/stats.h"

class Receiver {
public:
    struct Callbacks {
        std::function<void()> on_frame;                   // the mailbox stopped being empty
        std::function<void(std::string)> on_fatal_error;  // the thread has given up
    };

    // Takes packets only from host. Everything passed by reference must outlive this.
    Receiver(Fd udp, in_addr host, Decoder& decoder, ControlChannel& control, FrameMailbox& mailbox,
             AudioBuffer& audio, StreamCounters& counters, Callbacks callbacks);
    ~Receiver();

private:
    void run();

    Fd udp_;
    Fd stop_;
    const in_addr host_;
    Decoder& decoder_;
    ControlChannel& control_;
    FrameMailbox& mailbox_;
    AudioBuffer& audio_;
    StreamCounters& counters_;
    Callbacks callbacks_;
    std::thread thread_;
};
