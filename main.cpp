#include <cctype>
#include <cstdint>
#include <exception>
#include <iostream>
#include <string>
#include <algorithm>
#include <vector>

#include "include/bencode-parser.hpp"
#include "include/peer.hpp"
#include "include/socket.hpp"
#include "include/torrent.hpp"
#include "include/tracker.hpp"
#include "include/downloader.hpp"

namespace {

std::string formatPeerId(const PeerId& id) {
    std::string out;
    out.reserve(id.size());
    for (std::uint8_t b : id) {
        out.push_back(std::isprint(static_cast<unsigned char>(b)) ? static_cast<char>(b) : '.');
    }
    return out;
}

const char* messageName(MessageId id) {
    switch (id) {
        case MessageId::Choke:         return "Choke";
        case MessageId::Unchoke:       return "Unchoke";
        case MessageId::Interested:    return "Interested";
        case MessageId::NotInterested: return "NotInterested";
        case MessageId::Have:          return "Have";
        case MessageId::Bitfield:      return "Bitfield";
        case MessageId::Request:       return "Request";
        case MessageId::Piece:         return "Piece";
        case MessageId::Cancel:        return "Cancel";
    }
    return "Unknown/Extension";
}

} 

int main(int argc, char* argv[]) {
    if (argc < 2) {
        std::cerr << "Usage: " << argv[0] << " <path-to-torrent>\n";
        return 1;
    }

    try {
        std::string s = "d7:meaningi42e4:wiki7:bencodee";
        bencode::Value data = bencode::parse(s);
        std::cout << "[1] Bencode test (isDict): " << data.isDict() << "\n\n";

        TorrentFile torrent = loadTorrentFile(argv[1]);
        std::cout << "[2] Torrent metadata\n"
                  << "  Announce:     " << torrent.announce << "\n"
                  << "  Name:         " << torrent.name << "\n"
                  << "  Length:       " << torrent.length << "\n"
                  << "  Piece_length: " << torrent.piece_length << "\n"
                  << "  Piece_hashes: " << torrent.piece_hashes.size() << "\n"
                  << "  Info_hash:    " << toHex(torrent.info_hash) << "\n\n";

        PeerId peer_id = generatePeerId();
        TrackerResponse response = requestPeers(torrent, peer_id);

        std::cout << "[3] Tracker response\n"
                  << "  Our peer_id:  " << formatPeerId(peer_id) << "\n"
                  << "  Interval:     " << response.interval << " s\n"
                  << "  Peers found:  " << response.peers.size() << "\n";

        for (const Peer& peer : response.peers) {
            std::cout << "    " << peer.ip << ":" << peer.port << "\n";
        }
        std::cout << "\n";

        std::cout << "[4] Peer connection\n";
        downloadTorrent(torrent, peer_id, response.peers, torrent.name);
        std::cout << "Download complete: " << torrent.name << "\n";

    } catch (const std::exception& e) {
        std::cerr << "Error: " << e.what() << "\n";
        return 1;
    }

    return 0;
}