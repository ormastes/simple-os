# TUI Design — QEMU / Multi-Platform Release Matrix Monitor

**Date:** 2026-12-15 (KST)  
**Authority:** [gui_guide.md](../../07_guide/ui/gui_guide.md) · [icon_guide.md](../../07_guide/ui/icon_guide.md)

```text
╭─ Simple release/1.0.0 QEMU & Multi-Platform Matrix (96 Records) [thor: aarch64] ─╮
│ Sub-Lane          Compiler / Firmware       Accel    Cohort Status       Verdict  │
│───────────────────────────────────────────────────────────────────────────────────│
│ [x64] OVMF PE     bin/simple + OVMF_4M.fd   tcg      W1 fix + W2 boot    LIVE-QEMU│
│ [arm64] AAVMF     AAVMF_CODE + Limine/A9    kvm/tcg  #1312 fix + #1190   LIVE-QEMU│
│ [rv64] Baremetal  bin/simple + OpenSBI      tcg      fw_rv64 (#16)       LIVE-QEMU│
│ [rv32] Baremetal  bin/simple + .nandram     tcg      fw_rv32 (#13)       LIVE-QEMU│
│ [i686] OVMF IA32  OVMF32_CODE_4M.fd         --       Missing OVMF32      ENV-BLOCK│
│ [bsd] FreeBSD     qemu-img + xorriso        --       Missing qemu-img    ENV-BLOCK│
│ [rss] Stage2 #1464 HEAD Stage-2 + swap=0    native   Criteria 3,4+selft  PARTIAL  │
╰───────────────────────────────────────────────────────────────────────────────────╯
│ Tracking v2: 96/96 reviewed | .csm xxh3 sealed | closed only on original gate PASS│
╰───────────────────────────────────────────────────────────────────────────────────╯
```
