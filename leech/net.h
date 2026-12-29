// Thin POSIX socket helpers. IPv4 only. Failures throw std::system_error.
#pragma once

#include <netinet/in.h>

#include <cstdint>
#include <span>
#include <string>
#include <utility>

class Fd {
public:
    Fd() = default;
    explicit Fd(int fd) : fd_(fd) {}
    Fd(Fd&& other) noexcept : fd_(std::exchange(other.fd_, -1)) {}
    Fd& operator=(Fd&& other) noexcept {
        std::swap(fd_, other.fd_);
        return *this;
    }
    ~Fd();

    int get() const { return fd_; }
    explicit operator bool() const { return fd_ >= 0; }

private:
    int fd_ = -1;
};

sockaddr_in resolve(const std::string& host, uint16_t port);

Fd tcp_connect(const sockaddr_in& address);
Fd tcp_listen(uint16_t port);
Fd udp_socket();

void set_no_delay(const Fd& tcp);
// Asks for a kernel buffer of this size and logs if the system caps it lower.
void set_buffer_size(const Fd& socket, int option, int bytes);

// Returns false if the connection is gone.
bool send_all(const Fd& tcp, std::span<const uint8_t> bytes);
