# GUI Design — SimpleOS Desktop, Browser & File Vault (`liquid_*` & `aqua_*`)

**Date:** 2026-12-14 (KST)  
**Authority:** [gui_guide.md](../../07_guide/ui/gui_guide.md) · [icon_guide.md](../../07_guide/ui/icon_guide.md)

---

## 1. Visual Architecture Compliance

- **Two Co-Equal Families:** `liquid_dark` / `liquid_light` (`22/14/10px` G2 squircles, `28px` 3-pass blur, `6–7px` confined outer meniscus, Schlick Fresnel rim) and `aqua_light` / `aqua_dark` (`12/10/6px` micro-satin squircles, `20/22px` blur, `0px` refraction, dual hairline keyline + `1px` top catchlight).
- **Golden Material Layering Law:** Translucent glass strictly on floating top menubar (`30px`), window titlebar/unified toolbar (`40px`), and bottom Dock pill (`58px`). Primary content wells (`--app-content-well`: Simple Browser viewport, File Vault directory listing, Terminal buffer, Telemetry inspector) are `100%` opaque with `0px` backdrop blur.
- **Clean-Room Window Chrome & Icons:**
  - Right-aligned Simple Geometric Capsule window controls (`─` minimize, `□` maximize/restore, `×` close, `8px` gap). Zero red/yellow/green traffic lights; zero Win95 duplicate controls.
  - App icons strictly follow `icon_guide.md` (`82%` keyline, `n=4.2` squircle / `18.5%` satin, `110°` top-lit `<= 14%` gradient, Studio File Vault layered folder tab `"Files"` replacing Finder face, Orbital Meridian Globe `"Simple Browser"`).

## 2. Desktop Layout & Simple Browser / File Vault Composition (`1920x1080` / `3840x2160`)

```text
+----------------------------------------------------------------------------------+
| SimpleOS | Files  Edit  View  Bookmarks   [C2 SIMD-Retained]   [10:42:18]   [OK] |  <- 30px glass menubar
+----------------------------------------------------------------------------------+
|                                                                                  |
|   +--------------------------------------------+                                 |
|   | [Browser]  Simple Browser — Search  [─ □ ×]|  <- 40px translucent titlebar    |
|   | [←] [→] [↻] [⌂] | https://...       | [★]  |  <- integer-snapped 24px icons  |
|   |--------------------------------------------|                                 |
|   |  (100% opaque --app-content-well, 0px blur)|                                 |
|   |  +--------------------------------------+  |                                 |
|   |  | QEMU virtual machine            [🔍] |  |                                 |
|   |  +--------------------------------------+  |                                 |
|   |  • QEMU Documentation — Virtualization...  |  <- >= 7.0:1 WCAG AAA text      |
|   |    https://...                             |                                 |
|   +--------------------------------------------+                                 |
|                                   +-----------------------------------+          |
|                                   | [Files] File Vault — /home  [─ □ ×]|         |
|                                   |-----------------------------------|          |
|                                   |  (opaque well) run_token_8f2a.txt |          |
|                                   +-----------------------------------+          |
|                                                                                  |
|            [ [Fd] Files | [Wb] Browser | [>_] Term | [Sm] SysMon ]               |  <- Floating Dock pill
+----------------------------------------------------------------------------------+
```

## 3. Carbon 30-Point Visual Audit Binding (Wave `SOC-W7`)

Pure-Simple `Engine2D` captures for `liquid_dark`, `liquid_light`, `aqua_light`, and `aqua_dark` will be generated into `doc/06_spec/image/03_system/os/wm/simpleos_desktop_completion/`, opened directly via `read_file`, and scored against all 20 `gui_guide.md` + 10 `icon_guide.md` criteria (`>= 9.0/10` and `>= macOS` per item).
