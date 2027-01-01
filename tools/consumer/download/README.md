# Verified HTTPS downloads on hosted Linux

Install the source package with SPM. Use a self-hosted Simple compiler on
PATH and set SIMPLE_PROJECT_ROOT to an absolute Simple release/1.0.0 source
checkout. Build with a C compiler, GNU-compatible linker, libcurl development
headers and libcurl.so.4 (8.4 or later). The CLI uses Linux coreutils.

```sh
spm install simple-os --source --install-dir="$HOME/packages"
cd "$HOME/packages/simple-os"
sh tools/consumer/download/build.sh
python3 tools/consumer/download/smoke.py ./download
./download "$HTTPS_URL" archive.bin "$TRUSTED_SHA256"
```

Keep download and download.https together. The CLI resolves its sibling via Linux procfs, including when launched through PATH. Work in
a trusted directory writable only by you. Supply a single output file name
in that directory and an independently trusted lowercase SHA-256 digest.
Use public URLs without credentials or secrets. Command arguments can be
visible to other processes. The adapter honors SSL_CERT_FILE for a CA file.

Simple allocates a private staging directory. The C adapter streams a single
HTTPS 200 response through libcurl, checks write errors and syncs the file.
The connection timeout is 15 seconds and the total limit is 30 minutes.
The file size cap is 10 GiB. Redirects and partial responses are rejected.
Simple verifies the staged bytes and publishes by atomic hard link, which
requires a local filesystem with hard-link support. Existing destinations
are preserved. A crash can leave a private .download-* directory. Check
that a transfer is no longer running before cleaning it up.

| Exit | Result |
| --- | --- |
| 0 | Verified and published |
| 2 | Invalid arguments |
| 3 | Provider, TLS, network, response or write failure |
| 4 | Digest check failed |
| 5 | Staging or publication failed |

The smoke test needs Python 3 and OpenSSL. It serves a 16,777,472-byte
binary fixture over local TLS, compares every byte, and checks rejection of
plaintext transport, traversal, malformed hashes, an untrusted certificate,
truncation, redirects, a wrong digest, and existing files and symlinks.
The Linux x86-64 run used libcurl 8.18.0 and the rc.85 compiler with Simple
runtime source 69a8847290c0c4dccd97c0367067a2ec9939378a.

This is a one-shot hosted CLI. Durable queueing, resume, Browser and
SimpleOS wget integration, and the 10 GiB resource benchmark remain open.
