# Explorer: what the removed File Manager variants had and the Explorer lacks

Status: OPEN (feature). `apps/file_manager` was deleted on 2026-12-24; the
Explorer (`apps/file_explorer`) is the one file app.

Three File Manager variants existed. None of their extra features ran in
simple-os, so the deletion took none away, but they were written down as wanted:

1. The frozen copy in ormastes/simple (`src/os/apps/file_manager`, 482 lines,
   tested there by `sysmon_logviewer_filemanager_live_spec` and one step of
   `simpleos_p0_p1_desktop_apps_spec`): paging through 100+ entries, rename,
   trash and restore, a copy that can be cancelled, the app that opens a file
   type. The way for rename, trash, copy and move in the Explorer is
   `places/file_job.spl`; delete and move get wired next (its spec is 8 of 8 on the seed since f6e60fd9).
2. The class that `test/01_unit/os/apps/file_manager/file_manager_spec.spl`
   described (7 of its 49 cases passed against the os class): selection
   by keyboard (`select_next`, `select_prev`), a clipboard (`clipboard_path`,
   `clipboard_op`), a sort choice (`set_sort`), a show-hidden switch with its
   own cases. The Explorer has `handle_key`, `toggle_hidden` and `sort_by`, but
   no clipboard, no action that changes the sort field, and no case for
   selection by keyboard or for hidden files in the local place.
3. The class of simple-os itself (291 lines): everything it did is in the
   Explorer now (list, back, forward, up, refresh, five bookmarks). Its
   `open_entry` (start .smf and .elf files) had no caller.

Also open: the Explorer's HTML view shows the first 16 entries of the first
folder and "and N more"; it has no paging. The widget view (`build_ui`) is the
full one. The window title is still "File Manager".

From the 31 cases that went with `file_manager_spec.spl` (none of these ran
green against the os class), wanted in the Explorer with a case each:

- hidden files: off at the start, `toggle_hidden` both ways, in the local place;
- the selection after entering a folder, and selection by keyboard in the
  local place: next, previous, not past the last entry, not below the first;
- up at the root stays at the root;
- entries `.` and `..` in a listing: `.` stays, `..` goes to the parent;
- a link whose target is a folder is entered, not offered to the launcher
  (today the launcher is asked, opens nothing, and the window says so);
- an action that changes the sort field to size or date;
- a clipboard (path and operation) for copy and move between folders.
