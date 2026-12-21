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
constexpr std::uint32_t kBlockSize = 16384; 
constexpr std::size_t kMaxPipeline = 10; 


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

void PeerConnection::sendRequest(std::uint32_t index, std::uint32_t begin, std::uint32_t length) {
    std::array<std::uint8_t, 12> payload{};
    writeBe32(index, payload.data());
    writeBe32(begin, payload.data() + 4);
    writeBe32(length, payload.data() + 8);
    sendMessage(MessageId::Request, payload);
}
std::vector<std::uint8_t> PeerConnection::downloadPiece(std::uint32_t piece_index, std::uint32_t piece_size) {
    if (peer_choking_) {
        throw std::runtime_error("Cannot download piece while choked");
    }
    if (piece_size == 0) {
        return {};
    }

    std::vector<std::uint8_t> buffer(piece_size);
    const std::uint32_t num_blocks =
        piece_size / kBlockSize + (piece_size % kBlockSize != 0 ? 1u : 0u);
    std::vector<bool> received(num_blocks, false);

    std::uint32_t next_block = 0;
    std::uint32_t received_count = 0;
    std::size_t in_flight = 0;

    while (received_count < num_blocks) {
        while (in_flight < kMaxPipeline && next_block < num_blocks) {
            const std::uint32_t offset = next_block * kBlockSize;
            const std::uint32_t block_len = std::min(kBlockSize, piece_size - offset);
            sendRequest(piece_index, offset, block_len);
            ++next_block;
            ++in_flight;
        }

        PeerMessage msg = receiveMessage();
        if (peer_choking_) {
            throw std::runtime_error("Peer choked us during download");
        }
        if (msg.isKeepAlive() || *msg.id != MessageId::Piece) {
            continue;
        }
        if (msg.payload.size() < 8) {
            throw std::runtime_error("Malformed Piece message");
        }

        const std::uint32_t resp_index = readBe32(msg.payload.data());
        const std::uint32_t resp_begin = readBe32(msg.payload.data() + 4);
        const std::size_t data_len = msg.payload.size() - 8;

        if (resp_index != piece_index || resp_begin >= piece_size || resp_begin % kBlockSize != 0) {
            throw std::runtime_error("Unexpected Piece block (index/offset mismatch)");
        }

        const std::uint32_t expected_len = std::min(kBlockSize, piece_size - resp_begin);
        if (data_len != expected_len) {
            throw std::runtime_error("Unexpected Piece block length");
        }

        const std::uint32_t block_idx = resp_begin / kBlockSize;
        if (!received[block_idx]) {
            std::memcpy(buffer.data() + resp_begin, msg.payload.data() + 8, data_len);
            received[block_idx] = true;
            ++received_count;
            --in_flight;
        }
    }

    return buffer;
}