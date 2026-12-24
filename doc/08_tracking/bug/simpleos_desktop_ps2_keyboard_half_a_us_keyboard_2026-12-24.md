# The desktop's PS/2 route knew half a US keyboard

Status: FIXED by the change that adds this row, except the list at the end. P1.

State on main 9ed0831f (`compositor/ps2_wm_key_decode.spl`,
`Compositor.process_ps2_scancode`):

- text: letters, digits with their Shift characters, Space. None of
  `` ` - = [ ] \ ; ' , . / `` and their Shift characters, so no path, no
  option and no pipe could be typed in a window of the desktop;
- keys: Escape, Backspace, Tab, Enter. No arrows, Home, End, Page Up/Down,
  Insert, Delete, no function key but F11 (full screen);
- the E0 prefix was not kept: `E0 48` (Up) was read as `48`, which had no name,
  and the `E0 2A` / `E0 AA` a keyboard sends around an arrow set and cleared
  the Shift key;
- no Super key, so the shell's Meta shortcuts could not be pressed (`meta` was
  fixed false); no Caps Lock.

Not a fault of the keyboard driver: `drivers/input/ps2_keyboard.spl` decodes
all of this; the desktop's route does not go through it.

Covered now: `test/01_unit/os/compositor/ps2_us_keyboard_spec.spl`.

## Still open

- Other layouts than US: the table is one fixed layout; there is no setting.
- The keypad: its keys without the prefix (digits, `* - + .`), `E0 35`
  (keypad `/`) and Num Lock give nothing.
- Pause (`E1` prefix), Print Screen, the Menu key: nothing.
- A built-in tool window (no owner port) still gets only Escape, Backspace,
  Tab and Enter as keys; arrows and Delete reach windows with an owner and
  widget windows.
- The hosted route (`ps2_wm_scancode_from_canon`) still hands only the old
  set to an owner port.
- Pressed in QEMU: `/`, Shift with `/` and `-`, Up, Delete, Caps Lock, Super+T. The other new keys have unit cases only.
