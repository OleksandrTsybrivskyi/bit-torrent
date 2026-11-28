#include <array>
#include <cerrno>
#include <cstring>
#include <memory>
#include <netdb.h>
#include <stdexcept>
#include <sys/socket.h>
#include <sys/time.h>
#include <unistd.h>
#include <utility>

#include "../include/socket.hpp"

namespace {

    #ifdef MSG_NOSIGNAL
    constexpr int kSendFlags = MSG_NOSIGNAL;
    #else
    constexpr int kSendFlags = 0;
    #endif

    struct AddrInfoDeleter {
        void operator()(addrinfo* ptr) const noexcept {
            ::freeaddrinfo(ptr);
        }
    };

    using AddrInfoPtr = std::unique_ptr<addrinfo, AddrInfoDeleter>;

}

TcpSocket::TcpSocket(int fd) noexcept : fd_(fd) {}

TcpSocket::~TcpSocket() {
    close();
}

TcpSocket::TcpSocket(TcpSocket&& other) noexcept
    : fd_(std::exchange(other.fd_, -1)) {}

TcpSocket& TcpSocket::operator=(TcpSocket&& other) noexcept {
    if (this != &other) {
        close();
        fd_ = std::exchange(other.fd_, -1);
    }
    return *this;
}

bool TcpSocket::isOpen() const noexcept {
    return fd_ != -1;
}

void TcpSocket::close() noexcept {
    if (fd_ != -1) {
        ::close(std::exchange(fd_, -1));
    }
}

TcpSocket TcpSocket::connect(std::string_view host, std::uint16_t port, int timeout_sec) {
    std::string host_str(host);
    std::string port_str = std::to_string(port);

    addrinfo hints{};
    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_STREAM;

    addrinfo* raw_res = nullptr;
    int err = ::getaddrinfo(host_str.c_str(), port_str.c_str(), &hints, &raw_res);
    if (err != 0) {
        throw std::runtime_error(std::string("DNS lookup failed: ") + ::gai_strerror(err));
    }
    AddrInfoPtr result(raw_res);

    for (addrinfo* rp = result.get(); rp != nullptr; rp = rp->ai_next) {
        int fd = ::socket(rp->ai_family, rp->ai_socktype, rp->ai_protocol);
        if (fd == -1) {
            continue;
        }

        TcpSocket sock(fd);

        if (timeout_sec > 0) {
            timeval tv{};
            tv.tv_sec = timeout_sec;
            tv.tv_usec = 0;
            ::setsockopt(sock.fd_, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
            ::setsockopt(sock.fd_, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof(tv));
        }

#ifdef SO_NOSIGPIPE
        int on = 1;
        ::setsockopt(sock.fd_, SOL_SOCKET, SO_NOSIGPIPE, &on, sizeof(on));
#endif

        if (::connect(sock.fd_, rp->ai_addr, rp->ai_addrlen) == 0) {
            return sock;
        }
    }

    throw std::runtime_error("Failed to connect to " + host_str + ":" + port_str);
}

void TcpSocket::sendAll(std::span<const std::uint8_t> data) {
    if (!isOpen()) {
        throw std::runtime_error("sendAll failed: socket is closed");
    }

    std::size_t total_sent = 0;
    while (total_sent < data.size()) {
        ssize_t n = ::send(
            fd_,
            data.data() + total_sent,
            data.size() - total_sent,
            kSendFlags
        );

        if (n < 0) {
            if (errno == EINTR) {
                continue; // Виклик перервано сигналом ОС — просто повторюємо
            }
            throw std::runtime_error(std::string("send failed: ") + std::strerror(errno));
        }
        if (n == 0) {
            throw std::runtime_error("send failed: connection closed");
        }

        total_sent += static_cast<std::size_t>(n);
    }
}

void TcpSocket::sendAll(std::string_view data) {
    sendAll(std::span<const std::uint8_t>(
        reinterpret_cast<const std::uint8_t*>(data.data()),
        data.size()
    ));
}

std::vector<std::uint8_t> TcpSocket::recvExact(std::size_t size) {
    if (!isOpen()) {
        throw std::runtime_error("recvExact failed: socket is closed");
    }

    std::vector<std::uint8_t> buffer(size);
    std::size_t total_read = 0;

    while (total_read < size) {
        ssize_t n = ::recv(fd_, buffer.data() + total_read, size - total_read, 0);

        if (n < 0) {
            if (errno == EINTR) {
                continue;
            }
            throw std::runtime_error(std::string("recv failed: ") + std::strerror(errno));
        }
        if (n == 0) {
            throw std::runtime_error("recvExact failed: peer closed connection unexpectedly");
        }

        total_read += static_cast<std::size_t>(n);
    }

    return buffer;
}

std::string TcpSocket::recvUntilClose() {
    if (!isOpen()) {
        throw std::runtime_error("recvUntilClose failed: socket is closed");
    }

    std::string result;
    std::array<char, 4096> chunk{};

    while (true) {
        ssize_t n = ::recv(fd_, chunk.data(), chunk.size(), 0);

        if (n < 0) {
            if (errno == EINTR) {
                continue;
            }
            throw std::runtime_error(std::string("recv failed: ") + std::strerror(errno));
        }
        if (n == 0) {
            break;
        }

        result.append(chunk.data(), static_cast<std::size_t>(n));
    }

    return result;
}