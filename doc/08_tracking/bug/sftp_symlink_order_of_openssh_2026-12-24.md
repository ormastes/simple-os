# SFTP: OpenSSH's order of the names in a link request is not known to the server

Status: OPEN, P2. Read in the source, not run on SimpleOS.

- The draft of SFTP v3 names the link first and its target second. OpenSSH's client sends the target first and the link second; its own server expects that, and OpenSSH keeps it on purpose (`PROTOCOL`, section on `SSH2_FXP_SYMLINK`).
- `apps/sshd/ssh_sftp_v3.spl` follows the draft: `make_link(request.second_path, request.path)`.
- Reproduction, from the source: `ln -s /home/alice/a.txt /home/alice/link` with the OpenSSH client arrives as path `/home/alice/a.txt`, second path `/home/alice/link`. The server tries to make a link at `a.txt` that points to `link`. When `a.txt` exists this fails; when it does not, a wrong link is made and the client is told ok.
- With a relative target (`ln -s a.txt /home/alice/link`) the target is judged as a path of its own and refused as denied.
- The check that a target stays in the home looks at the second name. The first name is always checked, so an absolute target outside the home is refused in both orders.
- The Linux server makes no links and answers "not supported" in either order.
- Wanted: decide by the version string of the client, as other servers do, or take OpenSSH's order for all; a spec with both orders, then a check with the stock client.
