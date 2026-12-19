#include "../include/peer.hpp"

#include <algorithm>
#include <array>
#include <cstring>
#include <limits>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>

namespace {

constexpr std::string_view kProtocolStr = "BitTorrent protocol";
constexpr std::size_t kHandshakeSize = 68;           
constexpr std::uint32_t kMaxMessageLength = 1024 * 1024; 

std::uint32_t readBe32(const std::uint8_t* data) noexcept {
    return (static_cast<std::uint32_t>(data[0]) << 24) |
           (static_cast<std::uint32_t>(data[1]) << 16) |
           (static_cast<std::uint32_t>(data[2]) << 8)  |
            static_cast<std::uint32_t>(data[3]);
}

void writeBe32(std::uint32_t value, std::uint8_t* out) noexcept {
    out[0] = static_cast<std::uint8_t>((value >> 24) & 0xFFu);
    out[1] = static_cast<std::uint8_t>((value >> 16) & 0xFFu);
    out[2] = static_cast<std::uint8_t>((value >> 8)  & 0xFFu);
    out[3] = static_cast<std::uint8_t>(value & 0xFFu);
}

}

PeerConnection::PeerConnection(TcpSocket socket, Peer peer, PeerId remote_peer_id) noexcept
    : socket_(std::move(socket)),
      peer_(std::move(peer)),
      remote_peer_id_(remote_peer_id) {}

PeerConnection PeerConnection::connectAndHandshake(
    const Peer& peer,
    const Sha1Hash& info_hash,
    const PeerId& our_peer_id,
    int timeout_sec
) {
    TcpSocket sock = TcpSocket::connect(peer.ip, peer.port, timeout_sec);

    std::array<std::uint8_t, kHandshakeSize> handshake{};
    handshake[0] = static_cast<std::uint8_t>(kProtocolStr.size()); 
    std::memcpy(handshake.data() + 1, kProtocolStr.data(), kProtocolStr.size());
    std::memcpy(handshake.data() + 28, info_hash.data(), info_hash.size());
    std::memcpy(handshake.data() + 48, our_peer_id.data(), our_peer_id.size());

    sock.sendAll(handshake);

    std::vector<std::uint8_t> response = sock.recvExact(kHandshakeSize);

    if (response[0] != kProtocolStr.size() ||
        std::memcmp(response.data() + 1, kProtocolStr.data(), kProtocolStr.size()) != 0) {
        throw std::runtime_error("Invalid BitTorrent handshake protocol header");
    }

    if (std::memcmp(response.data() + 28, info_hash.data(), info_hash.size()) != 0) {
        throw std::runtime_error("Handshake info_hash mismatch");
    }

    PeerId remote_id{};
    std::copy_n(response.begin() + 48, remote_id.size(), remote_id.begin());

    return PeerConnection(std::move(sock), peer, remote_id);
}

void PeerConnection::sendMessage(MessageId id, std::span<const std::uint8_t> payload) {
    if (payload.size() > std::numeric_limits<std::uint32_t>::max() - 1) {
        throw std::runtime_error("Peer message payload is too large");
    }

    const auto length = static_cast<std::uint32_t>(1 + payload.size());
    std::vector<std::uint8_t> frame(4 + length);

    writeBe32(length, frame.data());
    frame[4] = static_cast<std::uint8_t>(id);
    if (!payload.empty()) {
        std::memcpy(frame.data() + 5, payload.data(), payload.size());
    }

    socket_.sendAll(frame);
}

void PeerConnection::sendInterested() {
    sendMessage(MessageId::Interested);
}

PeerMessage PeerConnection::receiveMessage() {
    std::vector<std::uint8_t> len_buf = socket_.recvExact(4);
    const std::uint32_t length = readBe32(len_buf.data());

    if (length == 0) {
        return PeerMessage{std::nullopt, {}};
    }

    if (length > kMaxMessageLength) {
        throw std::runtime_error("Peer message exceeds max allowed size: " + std::to_string(length));
    }

    std::vector<std::uint8_t> body = socket_.recvExact(length);

    PeerMessage msg;
    msg.id = static_cast<MessageId>(body[0]);
    msg.payload.assign(body.begin() + 1, body.end());

    switch (*msg.id) {
        case MessageId::Choke:
            peer_choking_ = true;
            break;
        case MessageId::Unchoke:
            peer_choking_ = false;
            break;
        case MessageId::Bitfield:
            bitfield_ = msg.payload;
            break;
        case MessageId::Have:
            if (msg.payload.size() == 4) {
                const std::size_t piece_index = readBe32(msg.payload.data());
                const std::size_t byte_index = piece_index / 8;
                const std::size_t bit_offset = 7 - (piece_index % 8);
                if (byte_index < kMaxMessageLength) {
                    if (byte_index >= bitfield_.size()) {
                        bitfield_.resize(byte_index + 1, 0);
                    }
                    bitfield_[byte_index] |= static_cast<std::uint8_t>(1u << bit_offset);
                }
            }
            break;
        default:
            break;
    }

    return msg;
}

bool PeerConnection::hasPiece(std::size_t piece_index) const noexcept {
    const std::size_t byte_index = piece_index / 8;
    if (byte_index >= bitfield_.size()) {
        return false;
    }
    const std::size_t bit_offset = 7 - (piece_index % 8);
    return (bitfield_[byte_index] & static_cast<std::uint8_t>(1u << bit_offset)) != 0;
}