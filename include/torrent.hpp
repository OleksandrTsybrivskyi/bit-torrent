#ifndef TORRENT_HPP
#define TORRENT_HPP

#include <array>
#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>
#include <span>

using Sha1Hash = std::array<std::uint8_t, 20>;

struct TorrentFile {
    std::string announce;
    std::string name;
    std::int64_t length = 0;
    std::int64_t piece_length = 0;
    std::vector<Sha1Hash> piece_hashes;
    Sha1Hash info_hash{};
};

TorrentFile loadTorrentFile(const std::filesystem::path& path);
std::string toHex(const Sha1Hash& hash);
Sha1Hash computeSha1(std::string_view data);
Sha1Hash computeSha1(std::span<const std::uint8_t> data);

#endif // TORRENT_HPP