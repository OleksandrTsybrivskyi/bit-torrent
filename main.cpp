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
        bool unchoked = false;
        for (const Peer& peer : response.peers) {
            std::cout << "  Trying " << peer.ip << ":" << peer.port << "... " << std::flush;
            try {
                PeerConnection conn = PeerConnection::connectAndHandshake(
                    peer, torrent.info_hash, peer_id, 5
                );
                std::cout << "Handshake OK! Remote ID: "
                          << formatPeerId(conn.remotePeerId()) << "\n";

                conn.sendInterested();

                constexpr int kMaxMessages = 50;
                for (int i = 0; i < kMaxMessages && conn.isChoked(); ++i) {
                    PeerMessage msg = conn.receiveMessage();
                    if (msg.isKeepAlive()) {
                        std::cout << "    <- KeepAlive\n";
                        continue;
                    }
                    std::cout << "    <- " << messageName(*msg.id)
                              << " (" << msg.payload.size() << " bytes)\n";
                }

                if (!conn.isChoked()) {
                    std::cout << "  Unchoked! Peer has piece #0: "
                              << (conn.hasPiece(0) ? "yes" : "no") << "\n";
                    unchoked = true;
                    std::uint32_t piece_idx = 0;
                    while (piece_idx < torrent.piece_hashes.size() && !conn.hasPiece(piece_idx)) {
                        ++piece_idx;
                    }

                    if (piece_idx < torrent.piece_hashes.size()) {
                        const auto piece_size = static_cast<std::uint32_t>(std::min<std::int64_t>(
                            torrent.piece_length,
                            torrent.length - static_cast<std::int64_t>(piece_idx) * torrent.piece_length
                        ));

                        std::cout << "  Downloading piece #" << piece_idx << " (" << piece_size << " bytes)... " << std::flush;
                        std::vector<std::uint8_t> data = conn.downloadPiece(piece_idx, piece_size);

                        // Якщо твій computeSha1 приймає std::string_view замість std::span<const uint8_t>,
                        // передай: std::string_view(reinterpret_cast<const char*>(data.data()), data.size())
                        bool hash_ok = (computeSha1(data) == torrent.piece_hashes[piece_idx]);
                        std::cout << (hash_ok ? "SHA-1 OK!\n" : "SHA-1 MISMATCH!\n");
                    }
                    break;
                }
                std::cout << "    Peer did not unchoke, trying next...\n";
            } catch (const std::exception& e) {
                std::cout << "failed (" << e.what() << ")\n";
            }
        }

        if (!unchoked) {
            std::cerr << "Could not get unchoked by any peer.\n";
            return 1;
        }
    } catch (const std::exception& e) {
        std::cerr << "Error: " << e.what() << "\n";
        return 1;
    }

    return 0;
}