# SimpleOS desktop at 3840x2160 dies after about five content frames

Status: REPAIRED on x86_64, 2026-12-29 (see the next section). First seen
2026-12-24. One run, figures below. **Library
fb4390dface (2026-12-23)**: it lacks the four memory repairs of 2026-12-24
(ff980c5e1e5, a798bda9df4, d8c75f32f37, 6452f7b8170), so this is the state of
that library, not of today's. The owner of the 4K memory question measures
main with today's library.

## Repaired 2026-12-29 (x86_64)

The desktop loop gives back what no root reaches when it is idle, and a frame
paints only what changed. The 4K desktop made 48 frames under KVM without a
panic (drag p50 47 ms, first frame 2.35 s). At 1280x800, 231 random actions made
1000 frames in 280 s; the heap stayed between 251 and 284 MB. A kernel that
fills each freed block with a pattern showed the same pictures and no fault.
arm64 and riscv64 were not measured.

## What was seen

simple-os main 8178f9d7, entry `gui_entry_desktop.spl` (asks for 3840x2160 by
itself), QEMU q35, UEFI, Limine, 2 GB, heap limit 0x20000000 (512 MB). Input
through QMP (`test/03_system/os/desktop/x86_64_desktop_input_qemu.shs`, first
form).

| Frame | What caused it | Heap after it (bytes) |
|---|---|---|
| 1 | first frame of the desktop | 397,590,944 |
| 2 | a press on the wallpaper | 414,679,136 |
| 3 | the dock item pressed | 434,774,704 |
| 4 | the Calculator window opened | 485,301,520 |
| 5 | the key 5 in the Calculator | 518,966,032 |
| 6 | the dock item Apps pressed | `[PANIC] heap exhausted`, heap_off=0x1fffffc0 req=0xa0 |

So a user has one window and one key. Each frame after the first costs 17 to
50 MB that is never given back.

## What makes it, as far as the log tells

The heap log names 96 large allocations in the run, all through one call site
(0x8006365, not resolved to a function here): 54 of 2.1 MB (0x200020) and 28
of about 16 MB (12 of 0xfadb20, 8 of 0xf393a0, 8 of 0xf25ca0). 16 MB is about
half of one 3840x2160 ARGB frame (33.2 MB). Several of them arrive with every
content frame; none is released. Which buffers they are was not looked up.

Related: `simpleos_heap_objects_never_released_2026-12-23.md` (nothing is
freed), `simpleos_wm_4k_footprint_exceeds_heap_window_2026-07-14.md` (the
first frame's size).

## At 1280x800 it grows too

Second run, 2026-12-24: simple-os main 9ed0831f, library 9422bef4ee5, the
input test's own 1280x800 entry. No panic in the six content frames the test
makes, but the heap line rises: 250.2, 250.2, 257.5, 286.5, 306.6, 319.9 MB
(frames 1 to 6, as the test prints them; in between it opens the Calculator
and types a key). Six frames do not tell whether it levels off. So the
small screen moves the end away; it is not shown to remove it.

## Until it is repaired

The input test builds a copy of the entry that asks for 1280x800. Anything
that needs more than a handful of frames (a file window with twenty presses)
can only be shown at a small screen.
