#include <cstring>
#include <fstream>
#include <openssl/sha.h>
#include <stdexcept>
#include <string_view>

#include "../include/torrent.hpp"
#include "../include/bencode-parser.hpp"

namespace {

    std::string readFileBinary(const std::filesystem::path& path) {
        std::ifstream file(path, std::ios::binary | std::ios::ate);
        if (!file) {
            throw std::runtime_error("Failed to open torrent file: " + path.string());
        }

        std::streampos file_size = file.tellg();
        if (file_size < 0) {
            throw std::runtime_error("Failed to determine file size");
        }

        std::string content(static_cast<std::size_t>(file_size), '\0');
        file.seekg(0, std::ios::beg);
        if (file_size > 0 && !file.read(content.data(), static_cast<std::streamsize>(file_size))) {
            throw std::runtime_error("Failed to read torrent file");
        }

        return content;
    }

    const bencode::Value& requireKey(const bencode::Dict& dict, const char* key) {
        auto it = dict.find(key);
        if (it == dict.end()) {
            throw std::runtime_error(std::string("Missing required field: ") + key);
        }
        return it->second;
    }



}

Sha1Hash computeSha1(std::string_view data) {
    Sha1Hash hash{};
    SHA1(reinterpret_cast<const unsigned char*>(data.data()), data.size(), hash.data());
    return hash;
}
Sha1Hash computeSha1(std::span<const std::uint8_t> data) {
    return computeSha1(std::string_view(
        reinterpret_cast<const char*>(data.data()), data.size()
    ));
}

TorrentFile loadTorrentFile(const std::filesystem::path& path) {
    std::string content = readFileBinary(path);
    bencode::Value root_val = bencode::parse(content);

    if (!root_val.isDict()) {
        throw std::runtime_error("Torrent root must be a dictionary");
    }
    const bencode::Dict& root = root_val.asDict();

    TorrentFile torrent;

    const bencode::Value& announce_val = requireKey(root, "announce");
    if (!announce_val.isString()) {
        throw std::runtime_error("Field 'announce' must be a string");
    }
    torrent.announce = announce_val.asString();

    const bencode::Value& info_val = requireKey(root, "info");
    if (!info_val.isDict()) {
        throw std::runtime_error("Field 'info' must be a dictionary");
    }
    torrent.info_hash = computeSha1(info_val.raw);

    const bencode::Dict& info = info_val.asDict();

    const bencode::Value& name_val = requireKey(info, "name");
    if (!name_val.isString()) {
        throw std::runtime_error("Field 'name' must be a string");
    }
    torrent.name = name_val.asString();

    if (auto it = info.find("files"); it != info.end()) {
        if (!it->second.isList()) {
            throw std::runtime_error("'files' must be a list");
        }
        std::int64_t total_length = 0;
        for (const bencode::Value& f : it->second.asList()) {
            if (!f.isDict()) {
                throw std::runtime_error("Each entry in 'files' must be a dictionary");
            }
            const bencode::Value& flen = requireKey(f.asDict(), "length");
            if (!flen.isInt() || flen.asInt() < 0) {
                throw std::runtime_error("Invalid file length in 'files'");
            }
            total_length += flen.asInt();
        }
        torrent.length = total_length;
    } else {
        const bencode::Value& length_val = requireKey(info, "length");
        if (!length_val.isInt()) {
            throw std::runtime_error("'length' must be an integer");
        }
        torrent.length = length_val.asInt();
    }

    if (torrent.length <= 0) {
        throw std::runtime_error("Total torrent length must be positive");
    }

    const bencode::Value& piece_len_val = requireKey(info, "piece length");
    if (!piece_len_val.isInt() || piece_len_val.asInt() <= 0) {
        throw std::runtime_error("Field 'piece length' must be a positive integer");
    }
    torrent.piece_length = piece_len_val.asInt();

    const bencode::Value& pieces_val = requireKey(info, "pieces");
    if (!pieces_val.isString()) {
        throw std::runtime_error("Field 'pieces' must be a string");
    }
    const std::string& pieces_raw = pieces_val.asString();
    if (pieces_raw.empty() || pieces_raw.size() % 20 != 0) {
        throw std::runtime_error("Field 'pieces' length must be a non-zero multiple of 20");
    }

    std::size_t piece_count = pieces_raw.size() / 20;
    std::size_t expected_count =
        static_cast<std::size_t>((torrent.length - 1) / torrent.piece_length + 1);
    if (piece_count != expected_count) {
        throw std::runtime_error("Piece hash count does not match file size");
    }

    torrent.piece_hashes.reserve(piece_count);
    for (std::size_t i = 0; i < piece_count; ++i) {
        Sha1Hash hash{};
        std::memcpy(hash.data(), pieces_raw.data() + i * 20, 20);
        torrent.piece_hashes.push_back(hash);
    }

    return torrent;
}

std::string toHex(const Sha1Hash& hash) {
    static constexpr char hex_chars[] = "0123456789abcdef";
    std::string result;
    result.reserve(hash.size() * 2);

    for (std::uint8_t byte : hash) {
        result.push_back(hex_chars[static_cast<std::size_t>(byte >> 4)]);
        result.push_back(hex_chars[static_cast<std::size_t>(byte & 0x0F)]);
    }

    return result;
}