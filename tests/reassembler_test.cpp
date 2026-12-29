#include "common/reassembler.h"

#include <algorithm>
#include <cstring>
#include <vector>

#include "check.h"
#include "common/packetizer.h"

using namespace proto;

namespace {

using Packet = std::vector<uint8_t>;

std::vector<uint8_t> payload_for(uint32_t id, size_t size) {
    std::vector<uint8_t> data(size);
    for (size_t i = 0; i < size; ++i) data[i] = static_cast<uint8_t>(id * 31 + i * 7);
    return data;
}

constexpr size_t kSize = 3 * kMaxMediaPayload + 100;  // four packets

std::vector<Packet> packets_for(uint32_t id, bool keyframe, size_t size = kSize) {
    std::vector<Packet> packets;
    const bool ok = packetize_video(payload_for(id, size), id, keyframe, now_us(),
                                    [&](const MediaHeader& header, std::span<const uint8_t> payload) {
                                        Packet packet(sizeof(header) + payload.size());
                                        std::memcpy(packet.data(), &header, sizeof(header));
                                        std::memcpy(packet.data() + sizeof(header), payload.data(),
                                                    payload.size());
                                        packets.push_back(std::move(packet));
                                    });
    CHECK(ok);
    return packets;
}

struct Receiver {
    Reassembler reassembler;
    std::vector<uint32_t> delivered;

    void push(const Packet& packet) {
        const Reassembler::Frame* frame = reassembler.push(packet, now_us());
        if (!frame) return;
        delivered.push_back(frame->frame_id);
        const auto expected = payload_for(frame->frame_id, frame->data.size());
        CHECK(std::ranges::equal(frame->data, expected));
        const uint8_t* padding = frame->data.data() + frame->data.size();
        CHECK(std::all_of(padding, padding + Reassembler::kPadding, [](uint8_t b) { return b == 0; }));
    }
    void push_all(const std::vector<Packet>& packets) {
        for (const Packet& packet : packets) push(packet);
    }
};

using Ids = std::vector<uint32_t>;

void in_order() {
    Receiver r;
    CHECK(r.reassembler.needs_keyframe());
    r.push_all(packets_for(0, true));
    r.push_all(packets_for(1, false, 1));                     // smallest frame
    r.push_all(packets_for(2, false, 2 * kMaxMediaPayload));  // exact multiple
    CHECK((r.delivered == Ids{0, 1, 2}));
    CHECK(!r.reassembler.needs_keyframe() && r.reassembler.lost_frames() == 0);
}

void reordered_packets() {
    Receiver r;
    auto key = packets_for(0, true);
    std::ranges::reverse(key);
    r.push_all(key);
    // Frame 2 starts before frame 1 has finished.
    const auto one = packets_for(1, false);
    const auto two = packets_for(2, false);
    r.push(one[0]);
    r.push(two[0]);
    r.push(one[2]);
    r.push(one[3]);
    r.push(two[1]);
    r.push(one[1]);
    r.push(two[3]);
    r.push(two[2]);
    CHECK((r.delivered == Ids{0, 1, 2}));
    CHECK(!r.reassembler.needs_keyframe());
}

void duplicates() {
    Receiver r;
    for (uint32_t id = 0; id < 3; ++id) {
        for (const Packet& packet : packets_for(id, id == 0)) {
            r.push(packet);
            r.push(packet);
        }
        r.push_all(packets_for(id, id == 0));  // the whole frame again, now stale
    }
    CHECK((r.delivered == Ids{0, 1, 2}));
    CHECK(!r.reassembler.needs_keyframe() && r.reassembler.lost_frames() == 0);
}

void lost_packet() {
    Receiver r;
    r.push_all(packets_for(0, true));
    auto one = packets_for(1, false);
    const Packet late = one[2];
    one.erase(one.begin() + 2);
    r.push_all(one);
    CHECK(!r.reassembler.needs_keyframe());  // may still be reordering
    r.push_all(packets_for(2, false));
    CHECK(r.reassembler.needs_keyframe() && r.reassembler.lost_frames() == 1);
    r.push(late);
    r.push_all(packets_for(3, false));
    r.push_all(packets_for(4, true));
    r.push_all(packets_for(5, false));
    CHECK((r.delivered == Ids{0, 4, 5}));
    CHECK(!r.reassembler.needs_keyframe());
    CHECK(r.reassembler.lost_frames() == 1 && r.reassembler.skipped_frames() == 2);
}

void lost_whole_frame() {
    Receiver r;
    r.push_all(packets_for(0, true));
    r.push_all(packets_for(2, false));
    CHECK(r.reassembler.needs_keyframe() && r.reassembler.lost_frames() == 1);
    r.push_all(packets_for(3, true));
    CHECK((r.delivered == Ids{0, 3}));
}

void keyframe_after_loss_needs_no_request() {
    Receiver r;
    r.push_all(packets_for(0, true));
    r.push_all(packets_for(2, true));
    CHECK((r.delivered == Ids{0, 2}));
    CHECK(!r.reassembler.needs_keyframe() && r.reassembler.lost_frames() == 1);
}

// Loss so heavy that no frame completes must still be noticed.
void no_frame_ever_completes() {
    Receiver r;
    r.push_all(packets_for(0, true));
    for (uint32_t id = 1; id <= 5; ++id) r.push(packets_for(id, false)[0]);
    CHECK(r.reassembler.needs_keyframe());
}

void frame_id_wrap() {
    Receiver r;
    const uint32_t start = 0xFFFFFFFE;
    for (uint32_t i = 0; i < 4; ++i) r.push_all(packets_for(start + i, i == 0));
    CHECK((r.delivered == Ids{0xFFFFFFFE, 0xFFFFFFFF, 0, 1}));
    CHECK(r.reassembler.lost_frames() == 0);
}

void malformed_packets_are_ignored() {
    Receiver r;
    const auto good = packets_for(0, true);
    const auto push_with = [&](auto&& change) {
        Packet packet = good[1];
        MediaHeader header;
        std::memcpy(&header, packet.data(), sizeof(header));
        change(header);
        std::memcpy(packet.data(), &header, sizeof(header));
        r.push(packet);
    };
    r.push(Packet{});
    r.push(Packet(sizeof(MediaHeader) - 1));
    push_with([](MediaHeader& h) { h.packet_count = 0; });
    push_with([](MediaHeader& h) { h.packet_count = 0xFFFF; });
    push_with([](MediaHeader& h) { h.packet_index = h.packet_count; });
    push_with([](MediaHeader& h) { h.payload_len = 1; });
    push_with([](MediaHeader& h) { h.stream = static_cast<uint8_t>(Stream::Audio); });
    r.push(Packet(good[1].begin(), good[1].end() - 1));  // truncated
    r.push_all(good);
    CHECK((r.delivered == Ids{0}));
}

void packetizer_refuses_bad_sizes() {
    const auto send = [](const MediaHeader&, std::span<const uint8_t>) { CHECK(false); };
    CHECK(!packetize_video({}, 0, true, 0, send));
    const std::vector<uint8_t> huge(kMaxPacketsPerFrame * kMaxMediaPayload + 1);
    CHECK(!packetize_video(huge, 0, true, 0, send));
}

void keyframe_requests() {
    constexpr uint64_t kRetry = KeyframeRequester::kRetryUs;
    KeyframeRequester q(1000);
    CHECK(!q.should_request(true, 1001));  // the first keyframe is on its way
    CHECK(q.should_request(true, 1000 + kRetry));
    CHECK(!q.should_request(false, 1001 + kRetry));
    CHECK(q.should_request(true, 1002 + kRetry));  // new loss: at once
    CHECK(!q.should_request(true, 1003 + kRetry));
    CHECK(q.should_request(true, 1002 + 2 * kRetry));
}

}  // namespace

int main() {
    in_order();
    reordered_packets();
    duplicates();
    lost_packet();
    lost_whole_frame();
    keyframe_after_loss_needs_no_request();
    no_frame_ever_completes();
    frame_id_wrap();
    malformed_packets_are_ignored();
    packetizer_refuses_bad_sizes();
    keyframe_requests();
}
