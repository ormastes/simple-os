# FAT32 directory changes: open data-loss risks

Status: open. Found by review of PR #19636. That PR fixed the related I/O-error
paths; these cases remain. Files are under `src/os/kernel/fs/`.

1. **Power cut during a rename.** The new name is written before the old one is
   deleted. A cut in between leaves two names on the same clusters. Deleting
   one name then frees the clusters of the other. After an I/O error in the
   same place, `_undo_rename` removes one name. If that also fails, changes are
   blocked, but a new mount or a recovery lifts the block while both names are
   still there. A fix needs a journal record for renames, or a check for a
   second name before clusters are freed.
2. **Reused directory slot.** `_dirent_matches` compares the cluster and size,
   not the file. If a file is deleted and a new file gets the same slot, first
   cluster and size, a handle to the old file can still write to the new one.
   A fix needs the handle to know when its entry was deleted.
3. **No flush inside a delete.** The name is deleted before its clusters are
   freed, but the disk is not flushed in between. A disk that reorders writes
   can leave a live name on freed clusters after a power cut.
4. **Changes stay blocked after a failed replacement.** `changes_blocked`,
   which a failed rename can also set, is cleared by `fat32_atomic_replace_recover` or a new mount. No production code
   calls that function yet, so after one failed replacement the volume accepts
   no changes until it is mounted again.

5. **Power cut between the two FAT copies.** Every FAT change writes the first
   copy, then the second. After a cut in between, the copies disagree. The
   driver then refuses to follow that chain (`_read_fat_entry`), so the file or
   directory cannot be read, and a later allocation that meets the entry fails
   too. No data is lost: copying the first FAT over the second repairs it, as
   `fat32_faults_spec.spl` shows. Nothing in SimpleOS does that repair yet. A
   mount could do it, but it must not hide a copy that is damaged for another
   reason.

6. **Files hidden behind a broken long name.** Lookup and listing stop at a
   long name they reject, so later files in that directory are invisible and
   the entry cannot be deleted. The driver itself wrote such names until
   2026-12-23, for example `a:b.txt`; it now refuses them
   (`fat32_name_storable`), and refuses new entries in a directory that holds
   one. Such a volume still needs a repair. Names outside ASCII, such as `日本.txt`, are refused too, because the
   driver cannot write UTF-16 yet.

7. **Smaller name problems** (review of 2026-12-23).
   - `readdir_at` reports success with a shortened list when it stops at a
     broken long name, and lookups there return ENOENT instead of EIO.
   - Case is ignored for ASCII letters only: `café` and `CAFÉ` are two names
     here and one name on Windows.
   - Short names with bytes above 0x7E are read as Latin-1, so one could match
     a different accented name.
   - `_builtin_binary_path_for_spawn` in `ipc/syscall_process.spl` mixes
     characters and bytes when it removes `.smf`.

A failed delete can also leave clusters that no file uses. That wastes space
and loses no data.
