#include "common/reassembler.h"

#include <cstring>

namespace proto {

namespace {

// Frame ids wrap, so order is the sign of the difference.
bool newer(uint32_t a, uint32_t b) { return static_cast<int32_t>(a - b) > 0; }

bool valid(const MediaHeader& h, size_t datagram_size) {
    if (h.stream != static_cast<uint8_t>(Stream::Video)) return false;
    if (h.packet_count == 0 || h.packet_count > kMaxPacketsPerFrame) return false;
    if (h.packet_index >= h.packet_count) return false;
    if (h.payload_len != datagram_size - sizeof(MediaHeader)) return false;
    const bool last = h.packet_index == h.packet_count - 1;
    return last ? h.payload_len > 0 && h.payload_len <= kMaxMediaPayload
                : h.payload_len == kMaxMediaPayload;
}

}  // namespace

const Reassembler::Frame* Reassembler::push(std::span<const uint8_t> datagram, uint64_t now_us) {
    if (datagram.size() < sizeof(MediaHeader)) return nullptr;
    MediaHeader header;
    std::memcpy(&header, datagram.data(), sizeof(header));
    if (!valid(header, datagram.size())) return nullptr;
    if (started_ && !newer(header.frame_id, last_id_)) return nullptr;

    Slot* slot = slot_for(header, now_us);
    if (!slot || slot->packet_count != header.packet_count || slot->seen[header.packet_index]) {
        return nullptr;
    }

    const size_t offset = header.packet_index * kMaxMediaPayload;
    std::memcpy(slot->data.data() + offset, datagram.data() + sizeof(header), header.payload_len);
    slot->seen[header.packet_index] = true;
    if (header.packet_index == header.packet_count - 1) {
        slot->size = offset + header.payload_len;
    }
    if (header.packet_index == 0) slot->host_latency_us = header.host_latency_us;
    return ++slot->received == slot->packet_count ? complete(*slot, header, now_us) : nullptr;
}

Reassembler::Slot* Reassembler::slot_for(const MediaHeader& header, uint64_t now_us) {
    Slot* free = nullptr;
    Slot* oldest = nullptr;
    for (Slot& slot : slots_) {
        if (!slot.active) {
            free = &slot;
        } else if (slot.frame_id == header.frame_id) {
            return &slot;
        } else if (!oldest || newer(oldest->frame_id, slot.frame_id)) {
            oldest = &slot;
        }
    }
    if (!free) {
        if (newer(oldest->frame_id, header.frame_id)) return nullptr;
        // Several newer frames have started and this one is still incomplete.
        needs_keyframe_ = true;
        free = oldest;
    }

    free->active = true;
    free->frame_id = header.frame_id;
    free->packet_count = header.packet_count;
    free->received = 0;
    free->first_packet_us = now_us;
    free->seen.assign(header.packet_count, false);
    const size_t capacity = header.packet_count * kMaxMediaPayload + kPadding;
    if (free->data.size() < capacity) free->data.resize(capacity);
    return free;
}

const Reassembler::Frame* Reassembler::complete(Slot& slot, const MediaHeader& header,
                                                uint64_t now_us) {
    if (started_ && slot.frame_id != last_id_ + 1) {
        lost_ += slot.frame_id - last_id_ - 1;
        needs_keyframe_ = true;
    }
    started_ = true;
    last_id_ = slot.frame_id;
    for (Slot& other : slots_) {
        if (!newer(other.frame_id, last_id_)) other.active = false;
    }

    const bool keyframe = header.flags & kFlagKeyframe;
    if (keyframe) needs_keyframe_ = false;
    if (needs_keyframe_) {
        ++skipped_;
        return nullptr;
    }

    std::memset(slot.data.data() + slot.size, 0, kPadding);
    frame_ = Frame{
        .data = std::span(slot.data).first(slot.size),
        .frame_id = slot.frame_id,
        .keyframe = keyframe,
        .capture_ts_us = header.capture_ts_us,
        .host_latency_us = slot.host_latency_us,
        .first_packet_us = slot.first_packet_us,
        .last_packet_us = now_us,
    };
    return &frame_;
}

}  // namespace proto
