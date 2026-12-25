# desktop_e2e_entry.spl exists twice and the two copies differ

Status: OPEN. Found by the duplicate search of 2026-12-24, by reading.

`arch/x86_64/desktop_e2e_entry.spl` (910 lines) and
`examples/simple_os/arch/x86_64/desktop_e2e_entry.spl` (925 lines) are the same
program with 19 differing lines. Six files name the first path
(`_QemuRunner/{scenario_catalog,runner_targets,os_build_run}.spl`,
`qemu_runner_part2.spl`, two system specs). Which one a build takes was not
followed. Wanted: one file, the other path removed or a one-line re-export.

Related, same search: `examples/simple_os/arch/arm64/gui_entry_desktop.spl:264`
draws its own file window text ("Desktop | Documents | Downloads | THEME.CSS"),
a made-up list; the x86_64 desktop shows the Explorer's real list since
2026-12-24. `examples/simple_os/arch/x86_64/boot/{auto_stubs,type_stubs}.c`
still define stubs named `apps__file_manager__*` (3 each) and 25 `rt_ftp_*`
stubs for externs that no longer exist in the library.
