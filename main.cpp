#include <cctype>
#include <cstdint>
#include <exception>
#include <filesystem>
#include <iostream>
#include <string>

#include "include/downloader.hpp"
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

}

int main(int argc, char* argv[]) {
    if (argc < 2 || argc > 3) {
        std::cerr << "Usage: " << argv[0] << " <path-to-torrent> [output-path]\n";
        return 1;
    }

    try {
        TorrentFile torrent = loadTorrentFile(argv[1]);
        const std::filesystem::path filename = std::filesystem::path(torrent.name).filename();
        std::filesystem::path output_path = filename;

        if (argc == 3) {
            std::filesystem::path arg(argv[2]);
            if (std::filesystem::is_directory(arg)) {
                output_path = arg / filename;
            } else {
                output_path = arg;
            }
        }

        std::cout << "[1] Torrent metadata\n"
                  << "  Announce:     " << torrent.announce << "\n"
                  << "  Name:         " << torrent.name << "\n"
                  << "  Length:       " << torrent.length << " bytes\n"
                  << "  Piece length: " << torrent.piece_length << " bytes\n"
                  << "  Pieces:       " << torrent.piece_hashes.size() << "\n"
                  << "  Info hash:    " << toHex(torrent.info_hash) << "\n\n";

        PeerId peer_id = generatePeerId();
        TrackerResponse response = requestPeers(torrent, peer_id);

        std::cout << "[2] Tracker response\n"
                  << "  Our peer_id:  " << formatPeerId(peer_id) << "\n"
                  << "  Interval:     " << response.interval << " s\n"
                  << "  Peers found:  " << response.peers.size() << "\n\n";

        if (response.peers.empty()) {
            std::cerr << "Error: tracker returned no peers.\n";
            return 1;
        }

        std::cout << "[3] Downloading to " << output_path.string() << "\n";
        downloadTorrent(torrent, peer_id, response.peers, output_path);
        std::cout << "Download complete: " << output_path.string() << "\n";

    } catch (const std::exception& e) {
        std::cerr << "Error: " << e.what() << "\n";
        return 1;
    }

    return 0;
}