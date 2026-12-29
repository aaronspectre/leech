#include "leech/net.h"

#include <netdb.h>
#include <netinet/tcp.h>
#include <sys/socket.h>
#include <unistd.h>

#include <cerrno>
#include <stdexcept>
#include <system_error>

#include "common/log.h"

namespace {

[[noreturn]] void fail(const char* what) {
    throw std::system_error(errno, std::generic_category(), what);
}

void set_option(int fd, int level, int option, int value) {
    if (setsockopt(fd, level, option, &value, sizeof(value)) != 0) fail("setsockopt");
}

}  // namespace

Fd::~Fd() {
    if (fd_ >= 0) close(fd_);
}

sockaddr_in resolve(const std::string& host, uint16_t port) {
    addrinfo hints{};
    hints.ai_family = AF_INET;
    addrinfo* result = nullptr;
    if (const int error = getaddrinfo(host.c_str(), nullptr, &hints, &result)) {
        throw std::runtime_error("cannot resolve " + host + ": " + gai_strerror(error));
    }
    sockaddr_in address = *reinterpret_cast<const sockaddr_in*>(result->ai_addr);
    freeaddrinfo(result);
    address.sin_port = htons(port);
    return address;
}

Fd tcp_connect(const sockaddr_in& address) {
    Fd fd(socket(AF_INET, SOCK_STREAM | SOCK_CLOEXEC, 0));
    if (!fd) fail("socket");
    if (connect(fd.get(), reinterpret_cast<const sockaddr*>(&address), sizeof(address)) != 0) {
        fail("cannot connect to host");
    }
    set_no_delay(fd);
    return fd;
}

Fd tcp_listen(uint16_t port) {
    Fd fd(socket(AF_INET, SOCK_STREAM | SOCK_CLOEXEC, 0));
    if (!fd) fail("socket");
    set_option(fd.get(), SOL_SOCKET, SO_REUSEADDR, 1);
    sockaddr_in address{};
    address.sin_family = AF_INET;
    address.sin_port = htons(port);
    if (bind(fd.get(), reinterpret_cast<const sockaddr*>(&address), sizeof(address)) != 0 ||
        listen(fd.get(), 1) != 0) {
        fail("cannot listen on TCP port");
    }
    return fd;
}

Fd udp_socket() {
    Fd fd(socket(AF_INET, SOCK_DGRAM | SOCK_CLOEXEC, 0));
    if (!fd) fail("socket");
    return fd;
}

void set_no_delay(const Fd& tcp) { set_option(tcp.get(), IPPROTO_TCP, TCP_NODELAY, 1); }

void set_buffer_size(const Fd& socket, int option, int bytes) {
    set_option(socket.get(), SOL_SOCKET, option, bytes);
    int actual = 0;
    socklen_t length = sizeof(actual);
    getsockopt(socket.get(), SOL_SOCKET, option, &actual, &length);
    // The kernel reports twice the usable size.
    if (actual / 2 < bytes) {
        log_line("socket buffer is {} KiB, wanted {} KiB; raise net.core.{}", actual / 2048,
                 bytes / 1024, option == SO_RCVBUF ? "rmem_max" : "wmem_max");
    }
}

bool send_all(const Fd& tcp, std::span<const uint8_t> bytes) {
    while (!bytes.empty()) {
        const ssize_t n = send(tcp.get(), bytes.data(), bytes.size(), MSG_NOSIGNAL);
        if (n < 0 && errno == EINTR) continue;
        if (n <= 0) return false;
        bytes = bytes.subspan(static_cast<size_t>(n));
    }
    return true;
}
