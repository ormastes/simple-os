# Desktop memory: give back what drawing a window takes

Status, 2026-12-24: **option B is decided; the kernel gets no scopes.** Step 1 is approved. Steps 2 and 3 wait for its figures. Step 4 may go on beside it, because every option needs it. Nothing is built yet.

Source read at simple-os 3a384621 and at release/1.0.0 of ormastes/simple of the same day.

## Decision
**Move the drawing of window content into a ring-3 program. Do not add scopes to the kernel.** Ring-3 programs on x86-64 already link the full runtime, which has working scopes and frees. The kernel would need new scopes over a heap it shares with drivers and more than 200 globals.

This alone does not make the desktop flat. The desktop's own drawing stays in the kernel (about 2.7 of 12.5 MB per frame) and needs its own releases.

## The problem in numbers
Boot at 3840x2160, Calculator, both picture repairs in: 12.5 MB per key frame, before 30.2.
- Rendering the Calculator's HTML: 8.6 MB. Each of the six keys changed the text (`2`, `23` ... `234567` are in the heap dump), and only that window was rendered. The kept picture is already used when title, text, size, scroll, theme and revision are equal (`desktop/_DesktopShell/shell_runtime_methods.spl`, `runtime_content_frames`). So no render was avoidable.
- The desktop's own drawing: about 2.7 MB. The rest is small.
- The shares are estimates from call samples; the totals are measured.

## Option A: scopes in the kernel
**What gives memory back.** The heap can: C `free` joins and reuses blocks, and `rt_array_free` uses it. What does nothing are the calls the compiler emits, `rt_free`, `rt_string_free` and `rt_dealloc`, because a value alone does not prove that nobody else holds it. A scope would not use those. It would note every block allocated since its start and pass each to C `free` at the end, except the ones moved out.

**What can dangle.** Anything a frame stores outside itself. The linked drawing modules have more than 200 globals that can hold a heap value: 309 are listed with file and line in `window_content_in_ring3_globals.txt`. The list is by module, not by proof that a frame writes each one. Groups:
- style sheets and selectors: `_css_extract_cache`, `_sel_cache`, `g_sb_index_cache`, `_web_style_memo_values`
- page layout: `_hnode_*_memo`, `_last_layout_hit_snapshot`, `_layout_images`, `g_lay_*`, `_web_doc_cache_*`
- fonts: `_run_memo_*`, `_gid_vals`, `_glyph_quad_memo_*`, `_sfnt_memo_*`, `_ttf_*`, `_pgt_*`
- window frames: `_sw_win_css_*`, `_wm_dock_icon_*`, `_wm_last_win_*`
- besides globals, fields of the desktop object: `baremetal_web_caches`, `baremetal_frame_cache_*`, the engines and the compositor

**How a value leaves.** A deep move out of the scope before its end, for the result and for every changed cache. The hosted runtime does this (`transient_promote`). It has had several faults of the missed-value kind, for example `transient_walk_misses_text_pointer_below_64k_2026-12-24`. Copying only the finished pixels out is simple; the caches are the hard part. They would have to be filled before the scope, cleared at its end, or moved out one by one.

**Poison mode.** At the end of a scope, fill each block with a fixed pattern and keep it out of use instead of freeing it. A stale read then shows a known bad value, and a check of all globals and desktop fields for addresses in poisoned blocks names the holder. It finds only what a test run reaches, so it lowers the risk and does not remove it.

**Interrupts and other tasks.** An earlier analysis says that on x86-64 nothing allocates in an interrupt: vectors end the program or stop the machine, system calls run with interrupts off, and a second CPU halts (`simpleos_heap_objects_never_released_2026-12-23`, read in the source, not tested). A program that gets a turn inside a frame would still allocate kernel memory into the open scope. The scope would have to belong to one task and be paused at every switch and system call.

**Cost of a mistake.** A missed holder corrupts the kernel, possibly many frames later.

## Option B: window content is drawn in ring 3 (decided)
- One drawing program receives title, HTML, size, scroll and theme, and writes pixels into memory shared with the desktop. The desktop copies them into its window picture, which it reuses.
- **What gives memory back:** the program opens a scope per picture. If something still grows, the desktop ends the program and starts it again, and the end of a process returns every page.
- **What can dangle:** the same caches, but inside one process without other tasks. A mistake ends that program, not the kernel. The poison mode above can be used there, on a Linux host too.
- **What is there already:** real scopes in ring 3, shown by `ring3_proof.shs` (10,000 events kept 0 bytes), programs with their own windows, and a pixel content kind (`WM_CONTENT_KIND_PIXEL_SURFACE`).
- **What is missing or unknown:**
  - pages shared between a program and the desktop; today's pixel store is read one pixel at a time
  - size and start time of a program that holds the HTML renderer and fonts
  - scopes with more than one thread: the runtime has one scope per process, so the program must draw with one thread
  - what the desktop shows while the program draws: the old picture

## Steps
1. On the host: one process draws 1,000 changing Calculator pictures with a scope for each. It must stay flat, with poison on. This finds the caches that matter and needs no change to the kernel or the runtime. Caches that dangle are listed with file and line first and repaired after a decision on the list.
2. The same program in ring 3 of x86-64, still without a window.
3. Shared pages and the desktop side, for the Calculator, then the file explorer.
4. The desktop's own 2.7 MB per frame: release the known single-owner lists by hand, as done today for the pixel lists.

Goal for the end: 100 frames with changed content at 3840x2160, and no growth after the first ten.

**Stop rule:** if step 1 is not flat, the plan falls back to ending the program after a number of pictures.

## Until then
Single repairs go on. Next: the search for `@keyframes` (1.6 MB per frame) and extra copies of the window picture when pixels are read back (1.8 MB).
