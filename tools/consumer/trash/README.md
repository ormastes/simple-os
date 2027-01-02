# Local reversible trash for a private Linux directory

Install the SimpleOS source package with SPM. Use a self-hosted Simple
compiler on PATH, a Simple release/1.0.0 checkout in SIMPLE_PROJECT_ROOT,
a C11 compiler, OpenSSL libcrypto development headers and Linux coreutils.

```sh
spm install simple-os --source --install-dir="$HOME/packages"
cd "$HOME/packages/simple-os"
sh tools/consumer/trash/build.sh
python3 tools/consumer/trash/smoke.py ./trash
```

Keep trash and trash.files together. Use the absolute path from a trusted
directory that you own with mode 0700. The current directory is the selected
root. Only immediate, owned, single-link regular files on its mount qualify.
Names must be printable ASCII without double quotes, slashes or backslashes.
Directories, symlinks, special files, special permission bits and the
reserved name .simple-trash are rejected.

```sh
tool="$HOME/packages/simple-os/trash"
cd "$PRIVATE_DIRECTORY"
"$tool" preview "a fixture"
"$tool" move "a fixture" "$PREVIEW_ID"
"$tool" list
"$tool" restore "$PREVIEW_ID"
```

Review the preview row before copying its 64-character ID into PREVIEW_ID.
It also shows byte length, owner UID and the quoted original name. Preview
does not create a store or change the selected file. The move checks the
root and file identities, name, mode, size, modification and change times.
The ID is an identity check, not an authorization secret or a content hash.

The original file moves into .simple-trash/ID/ under the same name. List
shows recoverable IDs. Restore verifies the stable part of the identity
and moves the file back to the original name without replacement. Rename
changes ctime, so restore excludes ctime from its check. If the original
name is occupied, both files stay in place. There is no permanent delete
action. This store is local to the selected directory and independent of
desktop trash. A backup is still needed for disk loss or content edits.

## Safety boundary

The Linux adapter uses pinned directory descriptors, no-follow opens,
statx birth times and mount IDs, an advisory lock, renameat2 with
RENAME_NOREPLACE and directory fsync. It validates again after rename and
attempts rollback without replacement if the object changed. Linux rename
does not atomically compare the inode against an expected value. Only use
this in a trusted root with other writers stopped. The lock coordinates
instances of this tool and cannot exclude other same-account programs.
Do not edit the store or its contents. Unsupported filesystems fail closed.

| Exit | Meaning |
| --- | --- |
| 0 | Completed |
| 2 | Invalid arguments |
| 3 | Unsafe, missing or unsupported object |
| 4 | Stale identity |
| 5 | Conflict or unavailable move |
| 6 | Move, rollback or durability uncertain. Inspect both locations before retry. |
| 7 | Directory busy |

The temporary Linux x86-64 fixture used rc.85 with runtime source
69a8847290c0c4dccd97c0367067a2ec9939378a. It covered stale file identity,
an edit with restored mtime, link and FIFO rejection, lock contention,
conflicting restore, byte and inode preservation, replay and a swapped
recovery payload. No user files were moved.
