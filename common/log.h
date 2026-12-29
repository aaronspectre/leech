#pragma once

#include <cstdio>
#include <format>
#include <string_view>
#include <utility>

// Log lines go to stderr until this is called. The file must outlive all logging.
void set_log_file(std::FILE* file);

void log_text(std::string_view text);

template <class... Args>
void log_line(std::format_string<Args...> fmt, Args&&... args) {
    log_text(std::format(fmt, std::forward<Args>(args)...));
}
