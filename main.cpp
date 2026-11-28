#include <iostream>
#include <string>

#include "include/bencode-parser.hpp"
#include "include/torrent.hpp"


int main() {
    std::string s = "d7:meaningi42e4:wiki7:bencodee";
    bencode::Value data = bencode::parse(s);
    std::cout << data.isDict() << '\n';

    TorrentFile f = loadTorrentFile("file.torrent");
    std::cout << "Announce: " << f.announce << std::endl;
    std::cout << "Name: " << f.name << std::endl;
    std::cout << "Length: " << f.length << std::endl;
    std::cout << "Piece_length: " << f.piece_length << std::endl;
    std::cout << "Piece_hashes: " << f.piece_hashes.size() << std::endl;
    std::cout << "Info_hash: " << toHex(f.info_hash) << std::endl;

    return 0;
}