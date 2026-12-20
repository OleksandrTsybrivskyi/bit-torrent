#include "../include/downloader.hpp"
#include "../include/peer.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

void downloadTorrent(
    const TorrentFile& torrent,
    const PeerId& peer_id,
    const std::vector<Peer>& peers,
    const std::filesystem::path& output_path
) {
    const std::size_t total_pieces = torrent.piece_hashes.size();
    if (total_pieces == 0) {
        throw std::runtime_error("Torrent has no pieces");
    }

    std::ofstream out(output_path, std::ios::binary | std::ios::trunc);
    if (!out) {
        throw std::runtime_error("Failed to open output file: " + output_path.string());
    }

    std::vector<bool> done(total_pieces, false);
    std::size_t remaining = total_pieces;

    for (const Peer& peer : peers) {
        if (remaining == 0) {
            break;
        }

        std::cout << "Peer " << peer.ip << ":" << peer.port << "... " << std::flush;
        try {
            PeerConnection conn = PeerConnection::connectAndHandshake(
                peer, torrent.info_hash, peer_id, 5
            );
            conn.sendInterested();

            constexpr int kMaxWaitMsgs = 50;
            for (int i = 0; i < kMaxWaitMsgs && conn.isChoked(); ++i) {
                conn.receiveMessage();
            }

            if (conn.isChoked()) {
                std::cout << "stayed choked\n";
                continue;
            }
            std::cout << "unchoked\n";

            for (std::size_t idx = 0; idx < total_pieces && remaining > 0; ++idx) {
                if (done[idx] || !conn.hasPiece(idx)) {
                    continue;
                }

                const std::int64_t offset = static_cast<std::int64_t>(idx) * torrent.piece_length;
                const auto piece_size = static_cast<std::uint32_t>(
                    std::min<std::int64_t>(torrent.piece_length, torrent.length - offset)
                );

                std::vector<std::uint8_t> data = conn.downloadPiece(
                    static_cast<std::uint32_t>(idx), piece_size
                );

                std::string_view view(reinterpret_cast<const char*>(data.data()), data.size());
                if (computeSha1(view) != torrent.piece_hashes[idx]) {
                    std::cerr << "  [!] Piece #" << idx << " SHA-1 mismatch, switching peer\n";
                    break;
                }

                out.seekp(static_cast<std::streamoff>(offset));
                out.write(reinterpret_cast<const char*>(data.data()),
                          static_cast<std::streamsize>(data.size()));
                if (!out) {
                    throw std::runtime_error("Disk write failed at piece #" + std::to_string(idx));
                }

                done[idx] = true;
                --remaining;

                const std::size_t completed = total_pieces - remaining;
                std::cout << "  [" << completed << "/" << total_pieces << "] piece #"
                          << idx << " OK\n";
            }
        } catch (const std::exception& e) {
            std::cout << "disconnected (" << e.what() << ")\n";
        }
    }

    out.flush();
    if (remaining > 0) {
        throw std::runtime_error(
            "Download incomplete: " + std::to_string(remaining) + " pieces remaining"
        );
    }
}