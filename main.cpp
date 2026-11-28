#include <iostream>
#include <string>
#include <exception>

#include "include/torrent.hpp"
#include "include/bencode-parser.hpp"
#include "include/socket.hpp"
#include "include/tracker.hpp"


int main(int argc, char* argv[]) {
    if (argc < 2) {
        std::cerr << "Usage: " << argv[0] << " <path-to-torrent>\n";
        return 1;
    }

    std::string s = "d7:meaningi42e4:wiki7:bencodee";
    bencode::Value data = bencode::parse(s);
    std::cout << data.isDict() << '\n';

    TorrentFile f = loadTorrentFile(argv[1]);
    std::cout << "Announce: " << f.announce << std::endl;
    std::cout << "Name: " << f.name << std::endl;
    std::cout << "Length: " << f.length << std::endl;
    std::cout << "Piece_length: " << f.piece_length << std::endl;
    std::cout << "Piece_hashes: " << f.piece_hashes.size() << std::endl;
    std::cout << "Info_hash: " << toHex(f.info_hash) << std::endl;


    try {
        TorrentFile torrent = loadTorrentFile(argv[1]);
        std::cout << "Name: " << torrent.name << "\n"
                  << "Announce: " << torrent.announce << "\n"
                  << "Info hash: " << toHex(torrent.info_hash) << "\n\n";

        PeerId peer_id = generatePeerId();
        TrackerResponse response = requestPeers(torrent, peer_id);

        std::cout << "Interval: " << response.interval << " s\n"
                  << "Peers found: " << response.peers.size() << "\n";

        for (const Peer& peer : response.peers) {
            std::cout << "  " << peer.ip << ":" << peer.port << "\n";
        }
    } catch (const std::exception& e) {
        std::cerr << "Error: " << e.what() << "\n";
        return 1;
    }

    return 0;
}