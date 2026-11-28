#ifndef SOCKET_HPP
#define SOCKET_HPP

#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

class TcpSocket {
    int fd_ = -1;

    explicit TcpSocket(int fd) noexcept;

public:
    TcpSocket() = default;
    ~TcpSocket();

    TcpSocket(const TcpSocket&) = delete;
    TcpSocket& operator=(const TcpSocket&) = delete;

    TcpSocket(TcpSocket&& other) noexcept;
    TcpSocket& operator=(TcpSocket&& other) noexcept;

    static TcpSocket connect(std::string_view host, std::uint16_t port, int timeout_sec = 5);

    bool isOpen() const noexcept;
    void close() noexcept;

    void sendAll(std::span<const std::uint8_t> data);
    void sendAll(std::string_view data);

    std::vector<std::uint8_t> recvExact(std::size_t size);

    std::string recvUntilClose();
};

#endif // SOCKET_HPP