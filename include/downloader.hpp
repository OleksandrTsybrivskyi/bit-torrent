#ifndef DOWNLOADER_HPP
#define DOWNLOADER_HPP

#include "torrent.hpp"
#include "tracker.hpp"

#include <filesystem>
#include <vector>

void downloadTorrent(
    const TorrentFile& torrent,
    const PeerId& peer_id,
    const std::vector<Peer>& peers,
    const std::filesystem::path& output_path
);

#endif // DOWNLOADER_HPP