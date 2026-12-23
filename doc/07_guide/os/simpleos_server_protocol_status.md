# SimpleOS server protocol status

The production hosted HTTP owner is `src/lib/nogc_async_mut/http_server/`.
Its TCP/TLS ALPN boundary accepts only absent/`http/1.1` and exact `h2`.
Unknown identifiers, including `h3`, are closed without HTTP/1.1 downgrade.
HTTP/3, QUIC, and WebTransport are unavailable until the end-to-end owners
required by `doc/04_architecture/simpleos_complete_os_hardening.md` exist.

The browser-facing Simple Web owners under `src/app/ui.web/` provide the
bounded HTTP/1.1 WebSocket upgrade path. This does not imply that the generic
HTTP server automatically upgrades arbitrary routes.

The SimpleOS SSH daemon uses configured public-key identities and bounded
channel admission. Its SFTP subsystem currently proves authenticated SFTP v3
negotiation and bounded framing only. It rejects duplicate initialization and
all filesystem operations because no VFS capability is injected. Do not
advertise file transfer through SFTP until that owner and a live OpenSSH SFTP
transcript exist. The legacy combined-server QEMU checker is not current
acceptance evidence because it builds with the Rust seed and probes a hardcoded
password; see the tracked bug records.

Current source-only checks cannot replace live evidence. Resume focused checks
after deploying an admitted Stage 4 `bin/simple`; then run the canonical HTTP
loopback specs and the SSH QEMU specs from their in-file operator instructions.
The production servers also do not yet publish the architecture's canonical
capability manifest; that wiring remains tracked and must precede any unified
protocol advertisement.

## dbd: damaged journal and second server

The database keeps its data in `/srv/data/db/DBD.LOG`. The server checks the
whole file at the start. When it is damaged, the server answers every command
with an error, changes nothing on the disk, and logs three things: what is
damaged (the record number), how many good records are before it, and one line
such as

```
[dbd] nothing changed; to start with the good records put this line into /srv/data/db/DBD.LOG.RECOVER: 41 <sha256 of the damaged file>
```

To go on with the good records, and to lose every record after them:

1. Write exactly that line (`41 <sha256>`) into `/srv/data/db/DBD.LOG.RECOVER`.
2. Start the server again. It first copies the damaged file to
   `/srv/data/db/DBD.LOG.QUARANTINE`, then writes a new `DBD.LOG` with the good
   records, and serves them.

The line is valid for this one damaged file only, so it may stay on the disk.
A different file that is already in `DBD.LOG.QUARANTINE` is never replaced: the
server refuses until it is moved away.

Before every write the server compares `DBD.LOG` with what it wrote last. If
another server changed it, the write fails, the log says so, and this server
answers only errors until it is started again. Two servers that compare at the
same moment can still collide: run one server for each disk.
