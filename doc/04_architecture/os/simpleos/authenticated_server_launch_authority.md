# Authenticated server launch authority

`os.kernel.loader.server_launch_grants` is the single policy owner for the
filesystem-launched `/SERVERS.ELF` process on x86_64, AArch64, and RV64.  All
three authenticated-media adapters select
`SPAWN_RECIPE_AUTHENTICATED_SERVER`; they do not reuse the generic
`APP_LAUNCHER` recipe.

The pouch contains seven non-delegable grants: execute `/SERVERS.ELF`, read the
complete leaf paths `/SYS/SERVER.HTM`, `/SYS/SRVDB.KEY`, `/SYS/SRVDB.CRT`, and
`/SYS/SRVDB.PK8`, and listen on TCP ports 8080 and 5433.  It contains no file
write/create, network-connect, process-spawn, filesystem-root, DBFS, FAT32, or
mount authority.  `future_server_data_authority` is an empty descriptive field,
not a capability; adding persistence requires a separately reviewed storage
owner and cannot silently authorize `/SERVER.SDN`.

The generic C-space mint preserves parent-token provenance and assigns bounded
generations.  Immediately before authenticated scheduler publication,
`capability_set_bind_owner` reconstructs the small pouch with the scheduler's
new task id while preserving kind, generation, token id, parent id, and depth.
The TCB therefore never publishes tokens still owned by the spawning task.

Construction and rebinding are each O(g) time and O(g) storage for `g = 7`.
They run once per authenticated process publication; no request-path lookup,
dispatch, allocation, or per-connection copy is introduced.

The former ARM compatibility policy built 24 tokens for this image (four broad
launch tokens, two reads, and eighteen `/SERVER.SDN*` read/write/create tokens).
The shared policy builds seven exact tokens, a 17-token / 70.8% reduction in
launch-time pouch storage and construction.  Runtime timing/RSS and optimizer
output require the admitted self-hosted binary; no seed substitution is valid.

## Dedicated DBD migration boundary

`os.kernel.loader.dbd_launch_grants_v1` owns a separate ten-grant pouch for
the canonical `/sys/services/dbd` image: execute that image, read only the
database credential/certificate/private-key leaves, read, write, and create only in the
canonical `/srv/data/db` subtree, and listen only on 5433. It has no ambient
filesystem authority, `/SYS/SERVER.HTM` read, or 8080 listener. The protected DBFS startup
receipt registry accepts a closed role set of legacy `/SERVERS.ELF` and this
DBD image; `/WEB.ELF` is outside that set and cannot redeem a server-data
receipt.

Direct open/create and rename dispatch copy each userspace pathname once,
canonicalize that kernel-owned value, and check authenticated managed-server
paths against the authoritative current scheduler TCB pouch. An unavailable,
unowned, stale, or non-pledged TCB is a terminal denial with no IPC-capability
fallback; unmanaged paths retain the existing IPC manager check. The same
canonical value is later used for namespace/backend selection. The generic
empty-path precheck is intentionally absent for those calls because it cannot
consume an attenuated subtree grant. Managed DBFS descriptor binding remains
fail-closed with `ENOSYS`; until that owner is wired, DBD cannot advertise live
filesystem durability. Its bounded journal also still uses whole-journal
transactional replacement per mutation, an explicit O(total journal bytes)
performance blocker for the future append/checkpoint owner.

The task-capability adoption wiring for the new DBD recipe uses one shared
filesystem-exec pouch owner on ARM64 and RV64. This is deliberately not a
claim of x86 runtime launch parity: x86 authenticated adoption receives
caller-owned capabilities and has no local minting seam to replace safely.

## Secret files: the reserved tree /SYS/SECRET/<SERVICE>/

FAT32 has no file modes. On such a volume the kernel grant is the only thing
that keeps a host key, account file or token store from other programs.

- `CapabilityKind.SecretTree(service, rights)` is the only grant that opens
  the tree. Every File, Mount and ambient grant is void there, whatever prefix
  it names and whoever minted it (`reserved_path_class` and
  `capability_kind_allows` in `capability_types.spl`).
- No code on main builds this grant yet, so today the tree is closed to every
  program. Direct grant, C-space delegation, reply transfer, `fork_cspace` and
  `mint_task_capability_set` refuse to pass it on.
- The rule is checked on the resolved place. `.` and `..` are resolved, `..` above
  the root stays there. A raw path that enters the tree and leaves it with `..` is
  refused too: it would show whether the folder on the way exists. The file system
  calls shorten the path first and never touch the tree then. Case, a trailing dot or
  space and short names like `SECRET~1` count as the tree. Inside it only the canonical
  spelling with upper-case 8.3 names is served; other spellings are refused, not repaired.
  `/` and `/SYS` can be read, but not renamed or removed.
- Opening by position (`vfs_state_positioned_open`, used by SFTP) and reading a program
  to start it (`resolve_executable_bytes`) are closed to the tree for everybody.
- A refusal in the tree is ENOENT in the file system calls and in the VFS service, and
  a listing of `/SYS` leaves the name out (`path_is_reserved`, `path_listing_hides`),
  so nobody learns what exists there. The number is -2 in every call, also for exec,
  dlopen and spawn, and the VFS service says "not found" for every missing name. A task
  without the right to start a program outside the tree still gets EACCES (-13). The
  rule itself can be noticed: making a folder there is "missing" where it would work
  elsewhere. `secret_tree_every_call_spec.spl` drives each call that takes a path; it
  fails when a handler copies a path and is not in its table.
- `SECRET~1`, a short name with a hash such as `SE1A2B~1`, and both with any other
  number count as the tree, though FAT may have given them to another folder of
  `/SYS`. The check sees only the text, and refusing a rare short name does no harm.
  That folder opens by its long name.
- A FAT32 entry has a long and a short name that need not look alike. The tree by its
  other name, or through the other name of `/SYS`, is "missing", and so is a second entry
  for it beside it, also when a folder cannot be read. `/SYS` cannot be changed by its
  other name.
  Every engine does this itself: `fat32_hidden_name` (VFS service, mount table, program
  loading, boot disk), `resolve_path` of the kernel's FAT32, and
  `common/boot/fat32_reserved_name.h` for the C walkers of x86_64 and arm64. New code that
  walks a FAT32 path needs it too.
- The kernel's own sshd runs as no task and has no grant. It reaches its files by
  `vfs_state_secret_open`, `_remove` and `_rename` in `vfs_boot_state.spl`: a service and a
  file name, never a path, on a FAT32 root volume only. It loads the host key and the
  accounts and calls `vfs_state_secret_seal` before it listens; from then on the road is
  closed until the next start. Only `apps/sshd/host_key_loader.spl` names these functions
  (`secret_road_callers_spec.spl`). There is no ambient set beside a stored secret: once the
  road was asked for, `spawn_authority_check_ambient` refuses everybody, and after an
  ambient spawn the road refuses.
- The VFS service sees only a client's port, so it serves the tree to nobody.
  It follows links itself (at most 40) and refuses a link it cannot read.

Some secrets do not live in the tree yet: `/srv/data`, `/SYS/SRVDB.KEY` and
`/SYS/SRVDB.PK8`. sshd moves its two, `/etc/accounts.sdn` and `/etc/hostseed`, into the
tree at its first start; they stay in the list for disks where that has not happened. `path_is_private` in
`capability_types.spl` is the one list of them, next to the rule for the tree. A view
of the whole disk, such as the desktop's `/`, hides them and answers "missing", and so does the check
before a program start. That is a barrier for today: a broad file grant still opens them in the file system calls, and
the rule stays that secrets move into `/SYS/SECRET`. Who writes each is in
`doc/08_tracking/bug/db/secrets_outside_the_reserved_tree_2026-12-24.sdn`.

Not protected, by design:

- Offline access: whoever can read or write the disk outside the running
  system can read and replace everything on it.
- A replaced server program. The file-exec path does not check a content hash
  at each start, so the server executables, their directory and every directory
  above must be writable by the installer only, until such a check exists.
- The same disk mounted at a second place: the rule goes by the absolute path.
- Kernel code that reads or writes the disk without a file check: `simpleos_fat32_stream_open`,
  `g_vfs_read_file_text`, `g_vfs_read_file_bytes`, `g_vfs_file_size`, `g_vfs_file_exists`,
  `g_vfs_write_file_*` and `g_vfs_delete_file`. The `cat` of the x86_64 serial shell uses
  them for any path. A program must not be able to choose the path of such a call.

Logs may name the path and the task, never the content.

A failed `chmod` never means "this volume has no modes". No server may store a
secret in the tree until a boot has shown that other programs cannot list or
open it; until then a server that needs one does not start from FAT32.
