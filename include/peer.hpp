#ifndef PEER_HPP
#define PEER_HPP

#include "socket.hpp"
#include "torrent.hpp"
#include "tracker.hpp"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <vector>

enum class MessageId : std::uint8_t {
    Choke = 0,
    Unchoke = 1,
    Interested = 2,
    NotInterested = 3,
    Have = 4,
    Bitfield = 5,
    Request = 6,
    Piece = 7,
    Cancel = 8
};

struct PeerMessage {
    std::optional<MessageId> id;  
    std::vector<std::uint8_t> payload;

    bool isKeepAlive() const noexcept {
        return !id.has_value();
    }
};

class PeerConnection {
    TcpSocket socket_;
    Peer peer_;
    PeerId remote_peer_id_{};
    bool peer_choking_ = true;        
    std::vector<std::uint8_t> bitfield_;

    PeerConnection(TcpSocket socket, Peer peer, PeerId remote_peer_id) noexcept;

public:
    PeerConnection(const PeerConnection&) = delete;
    PeerConnection& operator=(const PeerConnection&) = delete;
    PeerConnection(PeerConnection&&) noexcept = default;
    PeerConnection& operator=(PeerConnection&&) noexcept = default;
    ~PeerConnection() = default;

    static PeerConnection connectAndHandshake(
        const Peer& peer,
        const Sha1Hash& info_hash,
        const PeerId& our_peer_id,
        int timeout_sec = 5
    );

    void sendMessage(MessageId id, std::span<const std::uint8_t> payload = {});
    void sendInterested();
    void sendRequest(std::uint32_t index, std::uint32_t begin, std::uint32_t length);
    std::vector<std::uint8_t> downloadPiece(std::uint32_t piece_index, std::uint32_t piece_size);

    PeerMessage receiveMessage();

    const Peer& peer() const noexcept { return peer_; }
    const PeerId& remotePeerId() const noexcept { return remote_peer_id_; }
    bool isChoked() const noexcept { return peer_choking_; }

    bool hasPiece(std::size_t piece_index) const noexcept;
};

#endif // PEER_HPP