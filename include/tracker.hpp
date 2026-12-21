#ifndef TRACKER_HPP
#define TRACKER_HPP

#include "torrent.hpp"

#include <array>
#include <cstdint>
#include <string>
#include <vector>

using PeerId = std::array<std::uint8_t, 20>;

struct Peer {
    std::string ip;
    std::uint16_t port = 0;
};

struct TrackerResponse {
    std::int64_t interval = 0;
    std::vector<Peer> peers;  
};

PeerId generatePeerId();

TrackerResponse requestPeers(
    const TorrentFile& torrent,
    const PeerId& peer_id,
    std::uint16_t listen_port = 6881
);

#endif // TRACKER_HPP