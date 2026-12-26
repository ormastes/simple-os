# Apps compare key names the window system does not send

Status: OPEN. P2. Own small change after the keyboard change.

A window gets a key under the library's name
(`common.ui.key_code.canon_key_name`): lower case, `"up"`, `"pageup"`,
`"delete"`, `"escape"`, `"enter"`, `"f1"`. That is what the hosted route
always sent and what the PS/2 route sends since it knows these keys.

Apps compare other spellings (`"PageUp"`, `"Left"`, `"ArrowUp"`,
`"Escape"`, `"F5"`). Search on main 9ed0831f plus the keyboard change, for a
capitalised key name in a string, outside the specs: 26 files under `apps/`,
`compositor/` and `desktop/`. Most hits: `apps/drawer/drawer_app.spl` 18,
`apps/pdf_viewer/pdf_viewer.spl` 7, `apps/power_menu/power_menu_app.spl` 6,
`apps/package_manager/package_manager.spl` 5,
`apps/archive_manager/archive_manager.spl` 5, `apps/video_player`,
`apps/preview`, `apps/music_player` 4 each, `apps/image_viewer` 2.

Not checked file by file here: which of them also accept the lower-case
name (then nothing is wrong), and which of these apps a key reaches at all.
For those that compare the other spelling only, the key does nothing.

Decided: the apps compare the canonical names. No second mapping layer.

## Checked file by file (change on work/app-key-names-20261224)

Repaired, the canonical names only: archive_manager, drawer, image_viewer,
installer_gui, music_player, package_manager, pdf_viewer, power_menu, preview,
screen_locker, screenshot, video_player.

Nothing was wrong in the other files of the 26: calculator, editor and terminal
accept the lower-case names as well; the rest are labels of buttons ("Delete",
"Home", "Up") and no key names.

Still open:
- No code of the desktop hands a key to these twelve apps: only their specs
  call `handle_key`. Installer, screenshot and video player have no key case.
- `compositor/seat_event_router.spl` emits "F11", "Tab", "Ctrl", "Alt", and
  `desktop/_DesktopShell/shell_runtime_methods.spl` hands "Escape" to a built-in
  tool, which none of the three tools compares.
