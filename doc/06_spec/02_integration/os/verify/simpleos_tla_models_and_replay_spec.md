# SimpleOS TLA+ Models & Counterexample Replay Specification

- **Source spec:** `test/02_integration/os/verify/simpleos_tla_models_and_replay_spec.spl`
- **Status:** Executable SPipe manual (`0` stubs)

## Covered Scenarios
1. **Registry & Model Presence:** Confirms `os.wm_focus_capture_queue` and `os.gpu_slot_fence_lifecycle` exist in `app.verify.model_registry` and their `.tla`/`.cfg` specs declare `CaptureImpliesLiveWindow`, `EventualCaptureRelease`, `NoSlotReuseBeforeRetirement`, and `EventualSlotRetirement`.
2. **Honest ToolUnavailable & SSpec Counterexample Replay:** Verifies TLC reports exit `2` (`TLC unavailable`) cleanly without `tla2tools.jar`, and replays capture-close / stale-frame / slot-busy / stale-epoch counterexample guards directly against `SeatEventRouter` and `HostGpuSlotRing`.
