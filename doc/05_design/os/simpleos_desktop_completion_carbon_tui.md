# TUI Design — SimpleOS Qualification Telemetry & Diagnostic Monitor (24-Bit TrueColor)

**Date:** 2026-12-14 (KST)  
**Authority:** [gui_guide.md](../../07_guide/ui/gui_guide.md) §6.3 & §7 #19 · [icon_guide.md](../../07_guide/ui/icon_guide.md) §2.1 & §4.2

---

## 1. 24-Bit ANSI TrueColor TUI Layout

Harmonized 4-theme palettes (`liquid_dark`, `liquid_light`, `aqua_dark`, `aqua_light`) using fixed-width 2-char Studio TUI badges (`[Fd]`, `[Wb]`, `[>_]`, `[Sm]`) and tabular numerals (`tnum`) for headless/serial qualification monitoring:

```text
╭─ SimpleOS Qualification Monitor [liquid_dark] ── baseline: 3e5ba646867b ────────╮
│ Renderer   Accel  Res       FPS     p95(ms)  In->Pres(ms)  Live(MiB)  Verdict    │
│──────────────────────────────────────────────────────────────────────────────────│
│ [C0] Scal  tcg    1080p   14.20      70.40        72.10       48.2   ORACLE      │
│ [C1] SIMD  tcg    1080p   26.80      37.30        38.90       48.4   TRENDED     │
│ [C2] Ret   tcg    1080p   61.50      16.20        18.40       46.9   PASS-TCG    │
│ [H1] Host  none   1080p    0.00        --           --          --   ENV-BLOCKED │
│ [V1] Venus none   1080p    0.00        --           --          --   ENV-BLOCKED │
╰──────────────────────────────────────────────────────────────────────────────────╯
│ [Wb] E2E-SEARCH-01 (Controlled HTTPS): S1..S7 PASS | Google Live: NOT-RUN (tty)  │
╰──────────────────────────────────────────────────────────────────────────────────╯
```
