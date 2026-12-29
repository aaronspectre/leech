#include "common/log.h"

#include <atomic>
#include <string>

#include "common/clock.h"

namespace {
std::atomic<std::FILE*> g_file{nullptr};
}

void set_log_file(std::FILE* file) { g_file = file; }

void log_text(std::string_view text) {
    // One fwrite per line, so lines from different threads do not interleave.
    const std::string line = std::format("[{:.3f}] {}\n", static_cast<double>(now_us()) / 1e6, text);
    std::FILE* file = g_file.load();
    if (!file) file = stderr;
    std::fwrite(line.data(), 1, line.size(), file);
    std::fflush(file);
}
