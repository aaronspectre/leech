#include "common/clock_sync.h"

#include <cmath>

#include "check.h"

int main() {
    ClockSync sync;
    CHECK(!sync.offset_us());

    // Host an hour ahead; the reply took as long as the request.
    constexpr uint64_t kHour = 3'600'000'000;
    sync.add(1000, kHour + 1100, 1200);
    CHECK(sync.offset_us() == static_cast<int64_t>(kHour));

    // A delayed reply gives a wrong offset, and is passed over.
    sync.add(2000, kHour + 2100, 9000);
    CHECK(sync.offset_us() == static_cast<int64_t>(kHour));

    // Host behind the leech.
    ClockSync behind;
    behind.add(5000, 1100, 5200);
    CHECK(behind.offset_us() == -4000);

    // Half an hour at 100 ppm. One lucky exchange at the start must not count for ever.
    ClockSync drifting;
    for (uint64_t second = 0; second < 1800; ++second) {
        const uint64_t sent = second * 1'000'000;
        const uint64_t rtt = second == 0 ? 10 : 200 + second % 7 * 50;
        const auto true_offset = static_cast<double>(second) * 100;
        drifting.add(sent, sent + rtt / 2 + static_cast<uint64_t>(true_offset), sent + rtt);
        CHECK(std::abs(static_cast<double>(*drifting.offset_us()) - true_offset) <= 800);
    }
}
