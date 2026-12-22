# SimpleOS display and scanout merged plan

22 December 2026 KST. This is the SimpleOS part of the Simple release 1.0.0 merged plan
(`ormastes/simple`, `doc/03_plan/release/1.0.0/merged_session_plan_2026-12-22.md`).
All SimpleOS work lands here. `simple/src/os` is `phase1_frozen` and must not receive these changes.

## State

- Integration worktree `/home/yoon/dev/simple-os-merge-20261222`, branch
  `work/os-merge-20261222` = `origin/main` `c996e94` + os#60 (`bd5c5e96a792`,
  bounded XRGB8888 clear in a planned Linux DRM framebuffer). The merge is clean.
- `/home/yoon/dev/simple-os-gpgpu-display`, where the display session works, has
  dirty files identical to os#60.
- The EDID base parser and Linux DRM connector snapshot/acquire are already on `main` (#55).
  The copies left in the simple checkout's `src/os/drivers/gpu` are older and superseded.
- The os#60 CI fails at SDK acquisition because no attested Linux SDK is published yet.

## Next

1. Wait for the Simple SDK lane (step 2 of the Simple plan) to publish an attested Linux SDK. Re-run os#60 CI and land it.
2. Run clear guest scanout in QEMU on real firmware (OVMF/OpenSBI/AAVMF, never `-kernel`) and verify exact pixels.
3. Qualify a connected physical monitor on the dev board, keeping the serial/SSH transcript as evidence.
   All four DisplayPort connectors were disconnected at handover, so this step is blocked on hardware.
4. Then hand validated scanout to the Simple browser playback lane.
