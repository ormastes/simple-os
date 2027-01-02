# Inspect a torrent offline or receive a single authorized loopback file

Install the SimpleOS sources with SPM. On Linux, use a self-hosted Simple
compiler on PATH, a Simple release/1.0.0 checkout in SIMPLE_PROJECT_ROOT,
a C++17 compiler, pkg-config, Boost headers, OpenSSL, libtorrent-rasterbar
2.x development files and coreutils. The test peer needs Python 3 and
python3-libtorrent 2.x.

```sh
spm install simple-os --source --install-dir="$HOME/packages"
cd "$HOME/packages/simple-os"
sh tools/consumer/torrent/build.sh
/usr/bin/python3 tools/consumer/torrent/smoke.py ./torrent
python3 tools/consumer/torrent/independent.py ./torrent
python3 -B tools/consumer/torrent/magnet_smoke.py ./torrent
./torrent inspect "$META"
./torrent receive "$META" "$LOCAL_TCP_PORT" output.bin "$TRUSTED_SHA256"
```

Keep torrent and torrent.peer together. Use a trusted working directory
writable only by your account and an independently obtained lowercase
SHA-256. Offline inspect creates no session. It reports available v1 and
v2 info hashes, payload size and the private bit. The identifiers describe
metainfo and do not establish publisher identity.

Receive explicitly selects a local TCP peer at 127.0.0.1 on port 1024
through 65535. Use only a peer you are authorized to contact. The provider
filters addresses to this host, disables incoming transfers, DHT, PEX, LSD,
uTP and automatic port mapping, and drops tracker and web seed hints for
private and public torrents alike. It ends the session at completion or
after a 30-second polling deadline. No background seeding session runs.

The provider accepts single-file v1, v2 and hybrid metainfo up to 2 MiB
and limits decode depth to 24, tokens to 4096, pieces to 65536 and payload
to 1 GiB. It rejects nested paths and maps the payload to a fixed private
staging name. A v2 virtual pad does not count toward the payload size.
Simple checks the whole-file digest before publishing by no-clobber hard
link. The filesystem must support hard links. On interruption check for
a leftover private .torrent-* directory.

Exit 0 indicates success, 2 invalid arguments, 3 invalid metainfo or
transfer failure, 4 digest mismatch and 5 staging or publication failure.

The Linux x86-64 fixture used libtorrent 2.0.12, rc.85 and Simple runtime
source 69a8847290c0c4dccd97c0367067a2ec9939378a. A separate seed using
the stock Python bindings served a generated 262,400-byte private file
in all three formats. Tests checked exact bytes, incorrect digest, bad
port, malformed or unsafe metadata, conflicting output and a local tracker
and web-seed canary. The canary saw no connection. The original smoke test uses the same protocol
library on both ends.

## Exact magnet check

Inspect also generates a minimal magnet from the metainfo. To bind a
transfer to independently obtained swarm IDs, pass a trusted minimal
magnet as the last argument. Quote it to preserve both hybrid topics.

```sh
./torrent receive "$META" "$LOCAL_TCP_PORT" output.bin "$TRUSTED_SHA256" "$EXACT_MAGNET"
```

The provider requires a byte-for-byte match against the parsed metainfo
before opening a session. Use lowercase hexadecimal btih for v1, btmh
with the 1220 prefix for v2, and both topics in that order for hybrid.
Display names, tracker parameters and alternate encodings are rejected.
Checking an ID copied from the same file cannot establish publisher trust.
The receive command still requires a local metainfo file and authorized loopback peer.

The independent Python standard-library peer generates two 16 KiB pieces,
metainfo and both swarm IDs, then serves binary data on loopback. It
checks the v1 handshake for hybrid, truncated v2 for v2-only and exact
output bytes for all three formats. It also tests wrong topics, a missing
hybrid topic and a peer that leaves after serving a corrupted piece.
The last case can take the full 30-second deadline.

## Fetch metadata from an authorized local peer

Use an independently trusted exact magnet and file digest. This command
does not require a local .torrent file.

```sh
./torrent magnet "$EXACT_MAGNET" "$LOCAL_TCP_PORT" output.bin "$TRUSTED_SHA256"
```

The peer must accept two connections. A disk-disabled libtorrent session
requests BEP 9 metadata over the extension protocol with payload requests
disabled. It restricts metadata to 2 MiB minus the eight-byte metainfo
wrapper, 65,536 pieces and a 10-second polling deadline. The provider
wraps the exact info bytes, repeats the bounded single-file checks and
requires every swarm ID to match the canonical magnet. A separate session
then fetches the payload from the same loopback endpoint. Both sessions
disable discovery, trackers, web seeds and incoming connections. Only
the first enables the metadata extension. The same independent SHA-256
check and no-replace publication rules apply.

The Linux x86-64 standard-library peer in magnet_smoke.py served private
v1, v2 and hybrid metadata without using libtorrent. It checked a two-block
v1 metadata response, the appropriate swarm handshake, no PEX advertisement
and exact bytes for a single 16 KiB payload piece per format. Invalid
magnet parameters, path traversal and swapped metadata failed before
publication. A connect trace showed only loopback IP destinations.
The fixture does not qualify multi-piece v2 hash-layer exchange, multiple
files, public swarms, seeding policy, resume or durable queue integration.
