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
