// Restricted libtorrent provider. No tracker, web seed, LAN discovery or relay.
#include <sstream>
#include <libtorrent/load_torrent.hpp>
#include <libtorrent/disabled_disk_io.hpp>
#include <libtorrent/extensions/ut_metadata.hpp>
#include <libtorrent/magnet_uri.hpp>
#include <libtorrent/session.hpp>
#include <libtorrent/torrent_status.hpp>
#include <charconv>
#include <chrono>
#include <iostream>
#include <thread>
#include <sys/stat.h>
#include <fcntl.h>
#include <unistd.h>

namespace lt = libtorrent;
using namespace std::chrono_literals;

static constexpr int max_meta = 2 * 1024 * 1024;
static lt::add_torrent_params parse_meta(std::vector<char> const& bytes) {
    lt::load_torrent_limits limits;
    limits.max_buffer_size = max_meta;
    limits.max_pieces = 65536;
    limits.max_decode_depth = 24;
    limits.max_decode_tokens = 4096;
    auto root = lt::bdecode(bytes, limits.max_decode_depth, limits.max_decode_tokens);
    if (root.type() != lt::bdecode_node::dict_t || root.data_section().size() != static_cast<std::ptrdiff_t>(bytes.size()))
        throw std::invalid_argument("metainfo");
    auto info = root.dict_find_dict("info");
    if (!info || info.dict_find("files") || info.dict_find("symlink path"))
        throw std::invalid_argument("single file only");
    auto name = info.dict_find_string_value("name");
    if (name.empty() || name.size() > 255 || name == "." || name == ".." ||
        info.dict_find_string_value("name.utf-8", name) != name)
        throw std::invalid_argument("name");
    for (unsigned char c : name)
        if (c < 32 || c == 127 || c == '/' || c == '\\' || c == ':')
            throw std::invalid_argument("unsafe path");
    if (auto tree = info.dict_find("file tree")) {
        if (tree.type() != lt::bdecode_node::dict_t || tree.dict_size() != 1 ||
            tree.dict_at(0).first != name) throw std::invalid_argument("tree");
        auto leaf = tree.dict_find_dict(name);
        if (!leaf || leaf.dict_size() != 1 || !leaf.dict_find_dict(""))
            throw std::invalid_argument("nested");
    }
    auto p = lt::load_torrent_parsed(root, limits);
    if (!p.ti) throw std::invalid_argument("no info");
    // BEP 52 can add an implicit virtual pad after an unaligned final file.
    bool padded = p.ti->num_files() == 2 && p.ti->info_hashes().has_v2() &&
                  !p.ti->info_hashes().has_v1() && p.ti->files().pad_file_at(lt::file_index_t{1});
    auto first = lt::file_index_t{0};
    if ((p.ti->num_files() != 1 && !padded) || p.ti->files().pad_file_at(first) ||
        p.ti->files().file_size(first) <= 0 || p.ti->files().file_size(first) > 1073741824 ||
        p.ti->files().file_path(lt::file_index_t{0}) != name ||
        (p.ti->files().file_flags(lt::file_index_t{0}) & lt::file_storage::flag_symlink))
        throw std::invalid_argument("file");
    return p;
}

static lt::add_torrent_params read_meta(char const* file) {
    int fd = open(file, O_RDONLY | O_NOFOLLOW | O_NONBLOCK);
    struct stat st;
    if (fd < 0 || fstat(fd, &st) || !S_ISREG(st.st_mode) ||
        st.st_size <= 0 || st.st_size > max_meta) throw std::invalid_argument("size");
    std::vector<char> bytes(st.st_size);
    if (read(fd, bytes.data(), bytes.size()) != st.st_size) throw std::runtime_error("read");
    close(fd);
    return parse_meta(bytes);
}

static unsigned short port_number(std::string const& endpoint) {
    unsigned short port = 0;
    auto end = endpoint.data() + endpoint.size();
    auto parsed = std::from_chars(endpoint.data(), end, port);
    if (parsed.ec != std::errc{} || parsed.ptr != end || port < 1024) return 0;
    return port;
}

static lt::session_params loopback_session() {
    using settings = lt::settings_pack;
    settings config;
    config.set_str(settings::listen_interfaces, "127.0.0.1:0");
    config.set_str(settings::outgoing_interfaces, "127.0.0.1");
    config.set_str(settings::dht_bootstrap_nodes, "");
    for (auto key : {settings::enable_dht, settings::enable_lsd, settings::enable_upnp,
                     settings::enable_natpmp, settings::enable_outgoing_utp,
                     settings::enable_incoming_utp, settings::enable_incoming_tcp})
        config.set_bool(key, false);
    config.set_int(settings::connections_limit, 1);
    config.set_int(settings::max_metadata_size, max_meta - 8);
    config.set_int(settings::max_piece_count, 65536);
    lt::session_params params(config);
    params.extensions.clear();
    auto loopback = lt::make_address("127.0.0.1");
    params.ip_filter.add_rule(lt::make_address("0.0.0.0"), lt::make_address("255.255.255.255"), lt::ip_filter::blocked);
    params.ip_filter.add_rule(lt::make_address("::"), lt::make_address("ffff:ffff:ffff:ffff:ffff:ffff:ffff:ffff"), lt::ip_filter::blocked);
    params.ip_filter.add_rule(loopback, loopback, 0);
    return params;
}

static void restrict_peer(lt::add_torrent_params& p) {
    if (p.ti) {
        p.ti->clear_trackers();
        p.ti->set_web_seeds({});
    }
    p.trackers.clear();
    p.tracker_tiers.clear();
    p.url_seeds.clear();
    p.http_seeds.clear();
    p.dht_nodes.clear();
    p.peers.clear();
    p.flags |= lt::torrent_flags::override_trackers | lt::torrent_flags::override_web_seeds |
               lt::torrent_flags::disable_dht | lt::torrent_flags::disable_pex |
               lt::torrent_flags::disable_lsd | lt::torrent_flags::apply_ip_filter;
    p.flags &= ~(lt::torrent_flags::paused | lt::torrent_flags::auto_managed);
}

static int receive(lt::add_torrent_params p, char const* dir, unsigned short port) {
    auto params = loopback_session();
    auto loopback = lt::make_address("127.0.0.1");
    restrict_peer(p);
    p.save_path = dir;
    p.renamed_files[lt::file_index_t{0}] = "payload";
    lt::session session(std::move(params));
    auto handle = session.add_torrent(std::move(p));
    bool connected = false;
    auto deadline = std::chrono::steady_clock::now() + 30s;
    while (std::chrono::steady_clock::now() < deadline) {
        auto state = handle.status();
        if (state.errc) return 3;
        if (state.is_seeding) return 0;
        if (!connected && state.state == lt::torrent_status::downloading) {
            handle.connect_peer({loopback, port});
            connected = true;
        }
        std::this_thread::sleep_for(50ms);
    }
    return 3;
}

static std::string canonical(lt::info_hash_t const& ids) {
    std::ostringstream exact;
    exact << "magnet:?";
    if (ids.has_v1()) exact << "xt=urn:btih:" << ids.v1;
    if (ids.has_v1() && ids.has_v2()) exact << "&";
    if (ids.has_v2()) exact << "xt=urn:btmh:1220" << ids.v2;
    return exact.str();
}

// The metadata session cannot write to disk or acquire payload pieces.
// After it closes a separate, extension-free session uses validated metadata.
static lt::add_torrent_params exchange(std::string const& uri, char const* dir, unsigned short port) {
    if (uri.size() > 160) throw std::invalid_argument("magnet");
    auto p = lt::parse_magnet_uri(uri);
    if (canonical(p.info_hashes) != uri) throw std::invalid_argument("topics");
    restrict_peer(p);
    // stop_when_ready would pause before metadata exchange itself.
    p.flags |= lt::torrent_flags::upload_mode;
    p.file_priorities.assign(1, lt::dont_download);
    p.save_path = dir;
    auto params = loopback_session();
    params.disk_io_constructor = lt::disabled_disk_io_constructor;
    lt::session session(std::move(params));
    session.add_extension(&lt::create_ut_metadata_plugin);
    auto handle = session.add_torrent(std::move(p));
    handle.connect_peer({lt::make_address("127.0.0.1"), port});
    auto deadline = std::chrono::steady_clock::now() + 10s;
    while (std::chrono::steady_clock::now() < deadline) {
        auto state = handle.status();
        if (state.errc) break;
        if (state.has_metadata) {
            auto meta = handle.torrent_file();
            if (!meta) break;
            auto section = meta->info_section();
            if (section.empty() || section.size() > max_meta - 8) break;
            std::vector<char> bytes = {'d', '4', ':', 'i', 'n', 'f', 'o'};
            bytes.insert(bytes.end(), section.begin(), section.end());
            bytes.push_back('e');
            auto result = parse_meta(bytes);
            if (canonical(result.ti->info_hashes()) != uri) break;
            return result;
        }
        std::this_thread::sleep_for(50ms);
    }
    throw std::runtime_error("metadata unavailable");
}

int main(int argc, char** argv) try {
    if (argc != 2 && argc != 4 && argc != 5) return 2;
    unsigned short port = argc >= 4 ? port_number(argv[3]) : 0;
    if (argc >= 4 && !port) return 2;
    bool fetch = argc == 5 && std::string(argv[4]) == "--exchange";
    auto p = fetch ? exchange(argv[1], argv[2], port) : read_meta(argv[1]);
    auto ids = p.ti->info_hashes();
    if (argc == 5 && !fetch && canonical(ids) != argv[4]) return 3;
    if (argc >= 4) return receive(std::move(p), argv[2], port);
    std::cout << "magnet: " << canonical(ids) << '\n';
    if (ids.has_v1()) std::cout << "v1: " << ids.v1 << '\n';
    if (ids.has_v2()) std::cout << "v2: " << ids.v2 << '\n';
    std::cout << "bytes: " << p.ti->files().file_size(lt::file_index_t{0}) << "\nprivate: "
              << (p.ti->priv() ? "true" : "false") << '\n';
    return 0;
} catch (std::exception const&) {
    return 3;
}
