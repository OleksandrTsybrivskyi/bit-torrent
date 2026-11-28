

#include <charconv>
#include <cstddef>
#include <random>
#include <span>
#include <stdexcept>
#include <string_view>

#include "../include/torrent.hpp"
#include "../include/bencode-parser.hpp"
#include "../include/socket.hpp"
#include "../include/tracker.hpp"

namespace {

struct ParsedUrl {
    std::string host;
    std::uint16_t port = 80;
    std::string path;
};

ParsedUrl parseHttpUrl(std::string_view url) {
    constexpr std::string_view prefix = "http://";
    if (!url.starts_with(prefix)) {
        throw std::runtime_error("Only http:// tracker URLs are supported: " + std::string(url));
    }

    std::string_view rest = url.substr(prefix.size());
    std::size_t slash_pos = rest.find('/');

    std::string_view authority = (slash_pos == std::string_view::npos) ? rest : rest.substr(0, slash_pos);
    std::string_view path = (slash_pos == std::string_view::npos) ? "/" : rest.substr(slash_pos);

    ParsedUrl result;
    result.path = std::string(path);

    std::size_t colon_pos = authority.find(':');
    if (colon_pos == std::string_view::npos) {
        result.host = std::string(authority);
        result.port = 80;
    } else {
        result.host = std::string(authority.substr(0, colon_pos));
        std::string_view port_str = authority.substr(colon_pos + 1);

        std::uint16_t port = 0;
        auto [ptr, ec] = std::from_chars(port_str.data(), port_str.data() + port_str.size(), port);
        if (ec != std::errc{} || ptr != port_str.data() + port_str.size() || port == 0) {
            throw std::runtime_error("Invalid tracker port: " + std::string(port_str));
        }
        result.port = port;
    }

    if (result.host.empty()) {
        throw std::runtime_error("Empty tracker host in URL");
    }

    return result;
}

std::string urlEncode(std::span<const std::uint8_t> bytes) {
    static constexpr char hex[] = "0123456789ABCDEF";
    std::string encoded;
    encoded.reserve(bytes.size() * 3);

    for (std::uint8_t b : bytes) {
        bool is_unreserved =
            (b >= 'A' && b <= 'Z') || (b >= 'a' && b <= 'z') ||
            (b >= '0' && b <= '9') || b == '-' || b == '_' || b == '.' || b == '~';

        if (is_unreserved) {
            encoded.push_back(static_cast<char>(b));
        } else {
            encoded.push_back('%');
            encoded.push_back(hex[static_cast<std::size_t>(b >> 4)]);
            encoded.push_back(hex[static_cast<std::size_t>(b & 0x0F)]);
        }
    }

    return encoded;
}

std::string_view extractHttpBody(std::string_view response) {
    std::size_t header_end = response.find("\r\n\r\n");
    if (header_end == std::string_view::npos) {
        throw std::runtime_error("Malformed HTTP response: missing header separator");
    }

    std::size_t line_end = response.find("\r\n");
    std::string_view status_line = response.substr(0, line_end);
    if (status_line.find(" 200 ") == std::string_view::npos) {
        throw std::runtime_error("Tracker returned HTTP error: " + std::string(status_line));
    }

    return response.substr(header_end + 4);
}

std::vector<Peer> parseCompactPeers(std::string_view raw) {
    if (raw.size() % 6 != 0) {
        throw std::runtime_error("Invalid compact peers length (must be multiple of 6)");
    }

    std::vector<Peer> peers;
    peers.reserve(raw.size() / 6);

    for (std::size_t i = 0; i < raw.size(); i += 6) {
        auto b0 = static_cast<std::uint8_t>(raw[i]);
        auto b1 = static_cast<std::uint8_t>(raw[i + 1]);
        auto b2 = static_cast<std::uint8_t>(raw[i + 2]);
        auto b3 = static_cast<std::uint8_t>(raw[i + 3]);
        auto p_hi = static_cast<std::uint8_t>(raw[i + 4]);
        auto p_lo = static_cast<std::uint8_t>(raw[i + 5]);

        Peer peer;
        peer.ip = std::to_string(b0) + "." + std::to_string(b1) + "." +
                  std::to_string(b2) + "." + std::to_string(b3);
        peer.port = static_cast<std::uint16_t>(
            (static_cast<unsigned>(p_hi) << 8) | static_cast<unsigned>(p_lo)
        );
        peers.push_back(std::move(peer));
    }

    return peers;
}

std::vector<Peer> parseDictPeers(const bencode::List& list) {
    std::vector<Peer> peers;
    peers.reserve(list.size());

    for (const bencode::Value& item : list) {
        if (!item.isDict()) {
            continue;
        }
        const bencode::Dict& dict = item.asDict();
        auto ip_it = dict.find("ip");
        auto port_it = dict.find("port");
        if (ip_it == dict.end() || port_it == dict.end()) {
            continue;
        }
        if (!ip_it->second.isString() || !port_it->second.isInt()) {
            continue;
        }

        std::int64_t port = port_it->second.asInt();
        if (port <= 0 || port > 65535) {
            continue;
        }

        peers.push_back(Peer{ip_it->second.asString(), static_cast<std::uint16_t>(port)});
    }

    return peers;
}

}

PeerId generatePeerId() {
    PeerId id{};
    constexpr std::string_view prefix = "-UC0001-";
    for (std::size_t i = 0; i < prefix.size(); ++i) {
        id[i] = static_cast<std::uint8_t>(prefix[i]);
    }

    std::random_device rd;
    std::mt19937 rng(rd());
    std::uniform_int_distribution<int> dist(0, 9);

    for (std::size_t i = prefix.size(); i < id.size(); ++i) {
        id[i] = static_cast<std::uint8_t>('0' + dist(rng));
    }

    return id;
}

TrackerResponse requestPeers(
    const TorrentFile& torrent,
    const PeerId& peer_id,
    std::uint16_t listen_port
) {
    ParsedUrl url = parseHttpUrl(torrent.announce);

    char sep = (url.path.find('?') == std::string::npos) ? '?' : '&';
    std::string target = url.path + sep
        + "info_hash=" + urlEncode(torrent.info_hash)
        + "&peer_id=" + urlEncode(peer_id)
        + "&port=" + std::to_string(listen_port)
        + "&uploaded=0"
        + "&downloaded=0"
        + "&left=" + std::to_string(torrent.length)
        + "&compact=1"
        + "&event=started";

    std::string host_header = (url.port == 80)
        ? url.host
        : url.host + ":" + std::to_string(url.port);

    std::string request =
        "GET " + target + " HTTP/1.0\r\n"
        "Host: " + host_header + "\r\n"
        "User-Agent: UCU-BitTorrent/0.1\r\n"
        "Connection: close\r\n"
        "\r\n";

    TcpSocket sock = TcpSocket::connect(url.host, url.port, 10);
    sock.sendAll(request);
    std::string raw_response = sock.recvUntilClose();

    std::string_view body = extractHttpBody(raw_response);
    bencode::Value root_val = bencode::parse(body);
    if (!root_val.isDict()) {
        throw std::runtime_error("Tracker response body must be a bencode dictionary");
    }
    const bencode::Dict& root = root_val.asDict();

    auto fail_it = root.find("failure reason");
    if (fail_it != root.end() && fail_it->second.isString()) {
        throw std::runtime_error("Tracker failure: " + fail_it->second.asString());
    }

    TrackerResponse result;

    auto interval_it = root.find("interval");
    if (interval_it != root.end() && interval_it->second.isInt()) {
        result.interval = interval_it->second.asInt();
    }

    auto peers_it = root.find("peers");
    if (peers_it == root.end()) {
        throw std::runtime_error("Tracker response missing 'peers' field");
    }

    if (peers_it->second.isString()) {
        result.peers = parseCompactPeers(peers_it->second.asString());
    } else if (peers_it->second.isList()) {
        result.peers = parseDictPeers(peers_it->second.asList());
    } else {
        throw std::runtime_error("Unexpected type for 'peers' field in tracker response");
    }

    return result;
}