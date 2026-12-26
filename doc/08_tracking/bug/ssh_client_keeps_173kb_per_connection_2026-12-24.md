# SSH client: every connection keeps about 173 kB until the program ends

Status: OPEN. Priority: P1 for the desktop (terminal, file explorer): they connect many times in one process.

Measured 2026-12-24 with the native check program (`test/03_system/sftp_client/client_check_main.spl`, rc.78, aarch64 Linux, simple-os `e4117cc6`) against OpenSSH 9.6p1, 105 connections one after the other, each closed:

    rounds=105 rss_after_5=26544KB rss_at_end=43848KB kb_per_connection=173
    with a rekey each: rss_after_5=26732KB rss_at_end=44444KB kb_per_connection=177

The exit check passes anything under 200 kB (`client_check_main.spl`, `rounds`), so it does not hold this number down.

Cause, by the source: `SshConnection.over` and `SshPacketStream.over` make the buffers of a connection (packet stream, banner, key exchange, channel queues: about 180 kB, see the header of `apps/ssh_client/connection/ssh_connection.spl`), and compiled code keeps a list until the program ends. `close()` wipes the secrets and drops the connection, not the memory.

On SimpleOS it is worse and not measured: transient scopes answer 0 there, so the work of a login (about 15 MB by the Linux figure with the scopes off) stays as well.

Proposal: the buffers belong to a holder that outlives the connection. `close()` wipes them (every queue is already wiped by `ByteFifo.clear`) and gives them back; the next `SshConnection.over` takes them instead of making new ones. One holder per program is enough for the terminal (one connection per tab at a time needs one set per tab). The check then asks for less than 8 kB per connection, and the same run on SimpleOS gives the first figure there.

Not a fix: lowering the buffer sizes. The packet buffer must hold a 256 kB SFTP reply.

## Follow-up measurements (rc.78, OpenSSH 9.6p1, post-#358 and Wave 29A)

Post-`#358` (`SshConnectionBuffers` + `spare_channels` pool, detached `791b6f55`, `ormastes/simple` lib `3c24305b967f`):

    SSH_ROUNDS=105 plain:            rss_after_5=26176KB rss_at_end=30468KB kb_per_connection=42  (−131 kB/conn, −75.7% vs 173)
    SSH_ROUNDS=105 rekey_bytes=100:  rss_after_5=26308KB rss_at_end=31124KB kb_per_connection=48  (−129 kB/conn, −72.9% vs 177)
    SSH_REKEYS=200:                  rekeys=200 turns=320 grown_in_second_half=384KB bytes_per_rekey=3932

Scaling probe on post-`#358` (`pool=1 allocs=1 scope=0` throughout all rounds):

    SSH_ROUNDS=55 plain:             rss_after_5=26152KB rss_at_end=29460KB kb_per_connection=66  (+3308 KB / 50 rounds)
    SSH_ROUNDS=105 plain:            rss_after_5=26168KB rss_at_end=30776KB kb_per_connection=46  (+4608 KB / 100 rounds)
    SSH_ROUNDS=205 plain:            rss_after_5=26140KB rss_at_end=31276KB kb_per_connection=25  (+5136 KB / 200; marginal 105->205: 5.0 kB/conn)
    SSH_ROUNDS=405 plain:            rss_after_5=26152KB rss_at_end=32228KB kb_per_connection=15  (+6076 KB / 400; marginal 205->405: 4.8 kB/conn)
    over_only (205 rounds):          warm=4516KB end=5076KB each=2KB pool=1 allocs=1
    connect_only (205 rounds):       warm=22608KB i=55:23064KB i=105:23584KB i=205:24256KB end=24332KB each=8KB
    full (305 rounds):               warm=26068KB i=15:28640KB i=25:29364KB i=55:29876KB i=105:30844KB i=155:31164KB i=205:31428KB i=305:31964KB

Standalone `crypto_probe` (each op 205 times inside `transient_scope_begin()`/`end()`, zero SSH code):

    pure_ed25519_sign:               i=55 +108KB  i=105 +196KB   i=205 +268KB
    pure_ed25519_verify:             i=55  +60KB  i=105 +1560KB  i=205 +1620KB  (+1500 KB single step, then 0.6 kB/call)
    x25519_base:                     i=55  +60KB  i=105 +120KB   i=205 +180KB   (0.6 kB/call)
    x25519:                          i=55  +68KB  i=105 +132KB   i=205 +196KB   (0.6 kB/call)
    ssh_derive_keys:                 i=55  +60KB  i=105 +132KB   i=205 +204KB   (0.7 kB/call)

Root cause of the remaining `SSH_ROUNDS=105` figure (`42–46 kB/conn`):
1. The `#358` pool holds at `pool=1, allocs=1, scope=0`; the original `173 kB/conn` buffer leak is gone.
2. Most of the `SSH_ROUNDS=105` average comes from a one-time `~2.5–3.8 MB` allocator/runtime step in rounds 5–105 (matching the `+1500 KB` single step reproduced by `pure_ed25519_verify` alone inside `transient_scope`).
3. Wave 29A fixes remaining unscoped/unpooled items in `apps/ssh_client/connection/ssh_connection.spl`: pooled `channels: [SshChannel]` inside `SshConnectionBuffers` (with `buffers_returned` guards in `_slot`/`_live_slot`), scoped `begin_connect` address formatting and `_on_tcp_connected` `post_raw(ssh_client_version_wire())`, and skipped `_say_goodbye` when the socket is already closed or `fd < 0`.

Post-Wave-29A (`work/ssh-client-42kb-pool-20261227`, same `rc.78` and OpenSSH 9.6p1):

    SSH_ROUNDS=105 plain:            rss_after_5=26132KB rss_at_end=30488KB kb_per_connection=43
    SSH_ROUNDS=105 rekey_bytes=100:  rss_after_5=26324KB rss_at_end=30944KB kb_per_connection=46
    SSH_ROUNDS=205 plain:            rss_after_5=26180KB rss_at_end=30992KB kb_per_connection=24
    SSH_ROUNDS=405 plain:            rss_after_5=26208KB rss_at_end=31448KB kb_per_connection=13  (marginal 205->405: 2.3 kB/conn, down from 4.8 kB/conn)

Status remains `OPEN` pending Coordinator Tracking v2 review and any `ormastes/simple` runtime/allocator follow-up for the one-time step in rounds 5–105 (and SimpleOS baremetal measurement).
