// Restricted libtorrent provider. No tracker, web seed, LAN discovery or relay.
#include <sstream>
#include <libtorrent/load_torrent.hpp>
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

static lt::add_torrent_params read_meta(char const* file) {
    lt::load_torrent_limits limits;
    limits.max_buffer_size = 2 * 1024 * 1024;
    limits.max_pieces = 65536;
    limits.max_decode_depth = 24;
    limits.max_decode_tokens = 4096;
    int fd = open(file, O_RDONLY | O_NOFOLLOW | O_NONBLOCK);
    struct stat st;
    if (fd < 0 || fstat(fd, &st) || !S_ISREG(st.st_mode) ||
        st.st_size <= 0 || st.st_size > limits.max_buffer_size) throw std::invalid_argument("size");
    std::vector<char> bytes(st.st_size);
    if (read(fd, bytes.data(), bytes.size()) != st.st_size) throw std::runtime_error("read");
    close(fd);
    auto root = lt::bdecode(bytes, limits.max_decode_depth, limits.max_decode_tokens);
    if (root.type() != lt::bdecode_node::dict_t || root.data_section().size() != st.st_size)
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

static int receive(lt::add_torrent_params p, char const* dir, std::string const& endpoint) {
    unsigned short port = 0;
    auto end = endpoint.data() + endpoint.size();
    auto parsed = std::from_chars(endpoint.data(), end, port);
    if (parsed.ec != std::errc{} || parsed.ptr != end || port < 1024) return 2;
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
    lt::session_params params(config);
    params.extensions.clear();
    auto loopback = lt::make_address("127.0.0.1");
    params.ip_filter.add_rule(lt::make_address("0.0.0.0"), lt::make_address("255.255.255.255"), lt::ip_filter::blocked);
    params.ip_filter.add_rule(lt::make_address("::"), lt::make_address("ffff:ffff:ffff:ffff:ffff:ffff:ffff:ffff"), lt::ip_filter::blocked);
    params.ip_filter.add_rule(loopback, loopback, 0);
    p.ti->clear_trackers();
    p.ti->set_web_seeds({});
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

int main(int argc, char** argv) try {
    if (argc != 2 && argc != 4 && argc != 5) return 2;
    auto p = read_meta(argv[1]);
    auto ids = p.ti->info_hashes();
    // Bind every swarm identity to the same parsed object handed to receive.
    // Never accept discovery hints or credentials from a magnet.
    std::ostringstream exact;
    exact << "magnet:?";
    if (ids.has_v1()) exact << "xt=urn:btih:" << ids.v1;
    if (ids.has_v1() && ids.has_v2()) exact << "&";
    if (ids.has_v2()) exact << "xt=urn:btmh:1220" << ids.v2;
    if (argc == 5 && exact.str() != argv[4]) return 3;
    if (argc >= 4) return receive(std::move(p), argv[2], argv[3]);
    std::cout << "magnet: " << exact.str() << '\n';
    if (ids.has_v1()) std::cout << "v1: " << ids.v1 << '\n';
    if (ids.has_v2()) std::cout << "v2: " << ids.v2 << '\n';
    std::cout << "bytes: " << p.ti->files().file_size(lt::file_index_t{0}) << "\nprivate: "
              << (p.ti->priv() ? "true" : "false") << '\n';
    return 0;
} catch (std::exception const&) {
    return 3;
}
