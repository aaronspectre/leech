#include "common/control.h"

#include <vector>

#include "check.h"

using namespace proto;

namespace {

std::vector<uint8_t> sample_stream() {
    std::vector<uint8_t> bytes;
    const auto append = [&](const auto& message) {
        bytes.insert(bytes.end(), message.begin(), message.end());
    };
    append(encode(Hello{.version = kVersion, .codec = Codec::Hevc, .bit_depth = 10, .fps = 144,
                        .bitrate_kbps = 150'000, .udp_port = 47800}));
    append(encode_empty(MsgType::RequestIdr));
    append(encode(Key{.usage = 0x1234, .down = 1}));
    return bytes;
}

void check_sample(ControlReader& reader, std::vector<MsgType>& seen) {
    while (const auto message = reader.next()) {
        seen.push_back(message->type);
        if (const auto hello = message->as<Hello>()) {
            CHECK(hello->version == kVersion && hello->codec == Codec::Hevc);
            CHECK(hello->bit_depth == 10 && hello->fps == 144);
            CHECK(hello->bitrate_kbps == 150'000 && hello->udp_port == 47800);
        }
        if (const auto key = message->as<Key>()) CHECK(key->usage == 0x1234 && key->down == 1);
    }
}

const std::vector<MsgType> kExpected{MsgType::Hello, MsgType::RequestIdr, MsgType::Key};

void messages_in_one_read() {
    ControlReader reader;
    std::vector<MsgType> seen;
    reader.feed(sample_stream());
    check_sample(reader, seen);
    CHECK(seen == kExpected);
}

void messages_split_at_every_byte() {
    ControlReader reader;
    std::vector<MsgType> seen;
    for (const uint8_t byte : sample_stream()) {
        reader.feed({&byte, 1});
        check_sample(reader, seen);
    }
    CHECK(seen == kExpected);
}

void wrong_payload_size_is_not_parsed() {
    ControlReader reader;
    const uint8_t bytes[]{static_cast<uint8_t>(MsgType::Key), 1, 0, 0xFF};
    reader.feed(bytes);
    const auto message = reader.next();
    CHECK(message && message->type == MsgType::Key && !message->as<Key>());
}

void oversized_length_breaks_the_stream() {
    ControlReader reader;
    const uint8_t bytes[]{static_cast<uint8_t>(MsgType::Key), 0xFF, 0xFF};
    reader.feed(bytes);
    CHECK(!reader.next() && reader.broken());
}

}  // namespace

int main() {
    messages_in_one_read();
    messages_split_at_every_byte();
    wrong_payload_size_is_not_parsed();
    oversized_length_breaks_the_stream();
}
