# Explorer: a folder is listed by one readdir call, however large it is

Status: OPEN (file system layer). Found while wiring the desktop's Explorer, by reading.

`apps/file_explorer/places/local_steps.spl` `_list` makes ONE call of
`VfsManager.readdir(path)` and gets the whole folder. `step(handle, budget_ms)`
cannot split it, so the frame of the desktop that runs this step waits for the
whole listing. Everything after it is split: the Explorer takes 256 entries a
frame and sorts only up to 2,048 (`_FileExplorer/local_place.spl`).

Wanted: a call of the file system layer that reads a part of a folder (a
position and a count, or an open/next/close form) through `Filesystem` and
`VfsManager`. Then `_list` in `places/local_steps.spl` is the caller to change:
one part per piece of work.

Not measured: how long a large folder holds a frame on FAT32 or NVMe.
