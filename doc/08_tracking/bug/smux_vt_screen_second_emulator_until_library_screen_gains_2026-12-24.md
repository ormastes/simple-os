# smux keeps its own emulator until the library screen can carry its capture

Status: OPEN (feature, in order). Decided 2026-12-24.

smux has no program entry in simple-os: nothing outside `apps/smux` and the
tests imports `os.apps.smux`. Its users are in ormastes/simple
(`src/app/hosted_apps/smux_client.spl`, `src/app/llm_caret`) and use the frozen
`src/os` copy there. So nothing a user starts here runs this emulator today.

simple-os has two terminal emulators: `std.common.term.screen`
(`TerminalScreen`, used by `apps/terminal`) and smux's own
`apps/smux/vt_*.spl` (1,367 lines in seven files: screen 754, capture 135,
history 112, retention 112, capture_state 97, types 81, snapshot 76). Its
users are seven smux sources (service, pane_io_service, smux_remote,
client_view, frame_snapshot, pane_presentation, capture_cursor) and four specs with 62 cases
(`vt_screen_spec` 17, `vt_application_cursor_spec` 10,
`runtime_terminal_ref_spec` 18, `smux_capture_cursor_spec` 17).

smux's screen cannot be deleted today, because the library screen lacks:

1. Synchronized output (`?2026`): the last complete frame, text and styles,
   is shown while a program draws.
2. XTVERSION (`CSI > q`).
3. DECRQM (`CSI ? Pm $ p`).
4. Window size report (`CSI 18 t`).
5. Colour scheme (`CSI ? 996 n`).
6. OSC 10 / 11 colour questions.
7. Loss marks per cell (screen, history, alternate screen, frozen frame) and
   the count of discarded control strings.

Also different: DA2 (`CSI > c`) answers `>0;0;0c` in smux and `>1;10;0c` in
the library.

Decided order: the library screen gains 1 as a readable mode flag (the frozen
frame stays with the caller, which ends a freeze by its own timeout); 2-6 and
DA2 as one table of answers given by the host, off by default, never carrying
text from the program; 7 last, only if it costs the terminal no measurable
memory, else it stays a smux layer. Then the capture layer moves onto a
snapshot type (`VtScreen` is a value and callers compare before and after a
feed; `TerminalScreen` is fed in place) and `vt_*.spl` goes. The 62 cases keep
what they assert and are the proof.

`apps/smux/mux_model.spl`, an unused pure model that held the library's old
emulator (`std.common.term.emulator`), was deleted on 2026-12-24; simple-os
imports that emulator nowhere.
