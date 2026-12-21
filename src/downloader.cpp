#include "../include/downloader.hpp"
#include "../include/peer.hpp"
#include <algorithm>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace {

constexpr std::size_t kBarWidth = 40;

constexpr const char* kGreen = "\033[32m";
constexpr const char* kYellow = "\033[33m";
constexpr const char* kRed = "\033[31m";
constexpr const char* kReset = "\033[0m";
constexpr const char* kClearLine = "\033[K";

std::string formatSpeed(double bytes_per_sec) {
    std::ostringstream oss;
    oss << std::fixed;
    if (bytes_per_sec >= 1024.0 * 1024.0) {
        oss << std::setprecision(2) << (bytes_per_sec / (1024.0 * 1024.0)) << " MB/s";
    } else if (bytes_per_sec >= 1024.0) {
        oss << std::setprecision(1) << (bytes_per_sec / 1024.0) << " KB/s";
    } else {
        oss << std::setprecision(0) << bytes_per_sec << " B/s";
    }
    return oss.str();
}

void renderProgress(
    const std::vector<bool>& done,
    std::size_t completed,
    double speed_bps,
    std::size_t active_peers
) {
    const std::size_t total = done.size();
    const double percent = (100.0 * static_cast<double>(completed)) / static_cast<double>(total);

    std::ostringstream line;
    line << "\r[";
    for (std::size_t c = 0; c < kBarWidth; ++c) {
        const std::size_t start = (c * total) / kBarWidth;
        std::size_t end = ((c + 1) * total) / kBarWidth;
        if (end <= start) {
            end = start + 1;
        }

        const auto done_in_cell = static_cast<std::size_t>(std::count(
            done.begin() + static_cast<std::ptrdiff_t>(start),
            done.begin() + static_cast<std::ptrdiff_t>(end),
            true
        ));
        const std::size_t cell_size = end - start;

        if (done_in_cell == cell_size) {
            line << kGreen << "█";
        } else if (done_in_cell > 0) {
            line << kYellow << "▓";
        } else {
            line << kRed << "░";
        }
    }

    line << kReset << "] "
         << std::fixed << std::setprecision(1) << std::setw(5) << percent << "% | "
         << std::setw(10) << formatSpeed(speed_bps) << " | "
         << completed << "/" << total << " | peers: " << active_peers
         << kClearLine;

    std::cout << line.str() << std::flush;
}

} // namespace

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
    double speed_bps = 0.0;

    for (const Peer& peer : peers) {
        if (remaining == 0) {
            break;
        }

        std::cout << "\r" << kClearLine << "Peer " << peer.ip << ":" << peer.port << "... "
                  << std::flush;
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
            renderProgress(done, total_pieces - remaining, speed_bps, 1);

            for (std::size_t idx = 0; idx < total_pieces && remaining > 0; ++idx) {
                if (done[idx] || !conn.hasPiece(idx)) {
                    continue;
                }

                const std::int64_t offset = static_cast<std::int64_t>(idx) * torrent.piece_length;
                const auto piece_size = static_cast<std::uint32_t>(
                    std::min<std::int64_t>(torrent.piece_length, torrent.length - offset)
                );

                const auto t_start = std::chrono::steady_clock::now();
                std::vector<std::uint8_t> data = conn.downloadPiece(
                    static_cast<std::uint32_t>(idx), piece_size
                );
                const auto t_end = std::chrono::steady_clock::now();

                std::string_view view(reinterpret_cast<const char*>(data.data()), data.size());
                if (computeSha1(view) != torrent.piece_hashes[idx]) {
                    std::cerr << "\r" << kClearLine << "  [!] Piece #" << idx
                              << " SHA-1 mismatch, switching peer\n";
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

                const double elapsed = std::max(
                    std::chrono::duration<double>(t_end - t_start).count(), 1e-6
                );
                const double inst_speed = static_cast<double>(piece_size) / elapsed;
                speed_bps = (speed_bps == 0.0) ? inst_speed : (0.7 * speed_bps + 0.3 * inst_speed);

                renderProgress(done, total_pieces - remaining, speed_bps, 1);
            }
        } catch (const std::exception& e) {
            std::cout << "\r" << kClearLine << "  disconnected (" << e.what() << ")\n";
        }
    }

    if (remaining < total_pieces) {
        std::cout << "\n";
    }

    out.flush();
    if (remaining > 0) {
        throw std::runtime_error(
            "Download incomplete: " + std::to_string(remaining) + " pieces remaining"
        );
    }
}