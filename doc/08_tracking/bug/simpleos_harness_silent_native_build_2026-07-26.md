# SimpleOS WM harness: multi-hour kernel build is fully silent — misdiagnosed repeatedly as hang/crash

- **Date:** 2026-07-26
- **Lane:** `scripts/check/check-simpleos-wm-fullscreen-evidence.shs`, macOS host
- **Status:** wait-verify (harness-honesty half + scripts/qemu phase profile fixed; compiler-side flush + runtime verification pending)

## Symptom
During harness runs 3-8, both the harness stdout log and `$BUILD_DIR/native-build.out`
stay **0 bytes for the entire 2h+ kernel cranelift build**. Operators misdiagnosed the
silence as a hang or the nil-receiver crash at least twice
(`native_build_nil_receiver_crash_2026-07-25.md`), burning multiple 2700-7200s runs.

## Root cause (three stacked, none of them `--log off`)
1. **`--log off` is orthogonal.** It parses into `log_mode`
   (`src/app/io/_CliCompile/compile_targets.spl:111-117`) and is exported as
   `SIMPLE_OS_LOG_MODE`, which only decides whether the **compiled guest kernel**
   carries runtime serial-logging code. It adds/removes zero lines of build progress.
2. **The harness never enables the progress gates that already exist.** Per-module
   heartbeat `[NATIVE] compiling module: {name}`
   (`src/compiler/80.driver/driver_aot_output.spl:928`) and per-phase
   `[BOOTSTRAP-PHASE] +{elapsed_ms}ms ...` (`driver_log_helpers.spl:44-46`, 63 call
   sites) are gated behind `SIMPLE_COMPILER_TRACE=1` /
   `SIMPLE_COMPILER_PHASE_PROFILE=1`, which the harness does not set. No stage-start
   echoes exist in the harness either; its only output primitive is `emit_failure()`.
3. **stdout is never flushed per line.** `print` → `spl_print` → `fputs(stdout)` with
   no flush (`src/runtime/runtime.c:932-934`); under a file redirect libc
   fully-buffers, so even trace-enabled module lines lag by KBs.
   `eprint` (phase heartbeat) is effectively unbuffered and would appear live today.

## Zero-code-change mitigation (use in the next harness run)
Add to the native-build env prefix (harness `:603-605`):
`SIMPLE_COMPILER_TRACE=1` (or lighter `SIMPLE_COMPILER_PHASE_PROFILE=1`).
Optionally `--verbose` for driver start/finish lines. The stderr-side
`[BOOTSTRAP-PHASE]` lines appear live in the merged redirect.

## Minimal fix set (described, not yet applied)
- **Harness:** one-line stage-start echo with UTC timestamp before each major stage;
  optionally a background byte-count poller for `native-build.out`.
- **Compiler:** call the existing `rt_stdout_flush()` (`runtime_native.c:1575`) after
  each `[NATIVE] compiling module:` print so trace output is live under redirects.
- Both conform to the log-retention policy (level/env-gated, off by default).

## Landmine noted
The alternate `native_build_main.spl` double-subprocess dispatch path buffers the
child's entire output in a temp file and only prints after exit
(`process_ops.spl:83-130`, `native_build_main.spl:231-233`) — if a long build ever
routes through it, the same total-silence symptom returns with a different cause.

## Fix applied 2026-11-09 (harness honesty half; work/p3-simpleos-silent-20261109)

The stage-start echo, bounded heartbeat poller, and `SIMPLE_COMPILER_PHASE_PROFILE=1`
from the fix set above were already present in `build.shs` ( landed with the
`wm_native_build_with_progress` heartbeat). What was still missing — and is fixed
now — is that the harness treated a live-but-0-byte build log as healthy:

- The heartbeat and the post-build path now emit an explicit
  `[WM-BUILD] WARNING ... produced zero output` when `native-build.out` is empty,
  so the silent mode of this bug is surfaced instead of indistinguishable from a
  healthy build.
- `simpleos_wm_fullscreen_native_build_log_bytes` is recorded in `evidence.env`
  and the report, so a silent build is visible in the retained evidence.
- The wrapper now ends with the repo-conventional machine-readable verdict line
  `STATUS: PASS|FAIL|ERROR simpleos-wm-fullscreen-evidence`; a run that checked
  nothing (no kernel input hashed, no build attempted, no QEMU launch, no
  validated external artifact) is `STATUS: ERROR` with exit 2, never FAIL/PASS.
  `emit_failure` prints the verdict line and exits fail-closed (1=FAIL, 2=ERROR).

Verified with a stubbed admitted-runtime fixture (`build/p3-wm-stub/`): a fake
compiler whose native-build emits zero output and exits 0 is admitted as
`current-source-built` but now produces the WARNING, `native_build_log_bytes=0`
evidence, and a final verdict line; a failing native-build (exit 3) ends
`STATUS: FAIL reason=wm-simple-web-build-failed` exit 1; a no-input run ends
`STATUS: ERROR reason=simple-bin-missing checked=0` exit 2.

Still open (out of scope here, seed/compiler scope): root cause #3 — per-line
`rt_stdout_flush()` after `[NATIVE] compiling module:` prints in the compiler, and
the `native_build_main.spl` double-subprocess buffering landmine.

## Verification 2026-11-25 (P3 ledger lane, Windows host)

STALE-CLOSED for the harness-honesty half. The 2026-11-09 fix is present in
current source, confirmed by code inspection:

- `scripts/check/lib/simpleos-wm-fullscreen/build.shs:154` — the
  `[WM-BUILD] WARNING ... native-build produced zero output` line, citing
  this bug doc.
- `scripts/check/lib/simpleos-wm-fullscreen/report.shs:53` —
  `simpleos_wm_fullscreen_native_build_log_bytes` recorded in evidence.
- `scripts/check/lib/simpleos-wm-fullscreen/admission.shs:518-525` — the
  machine-readable verdict lines `STATUS: PASS|FAIL|ERROR
  simpleos-wm-fullscreen-evidence`, with `checked=0` on the ERROR path.

Live QEMU execution is environment-blocked on this Windows host (macOS/QEMU
lane), so verification is by inspection only. Still-open remainder (compiler
`rt_stdout_flush()` after per-module prints; `native_build_main.spl`
double-subprocess buffering landmine) is seed/compiler scope, unchanged.
Status header updated to reflect the 2026-11-09 fix.


## BF-10 Fix & Verification Status (2026-11-26)

- **Code fix:** Updated `scripts/qemu/check_simpleos_arm64_clang_compile.shs` to default `SIMPLE_COMPILER_PHASE_PROFILE="${SIMPLE_COMPILER_PHASE_PROFILE:-1}"` and emit an explicit `[a64-clang] WARNING: kernel build produced zero-byte log ($OUT/kernel-build.log)` diagnostic instead of failing silently when native-build produces zero output, complementing the existing `scripts/check/lib/simpleos-wm-fullscreen/build.shs` harness-honesty fix. Compiler/runtime stdout flushing (`rt_stdout_flush()` in `src/compiler/` and `src/runtime/`) remains outside BF-10 file ownership.
- **Host verification (`SIMPLE_LIB=src`):**
  - `sh -n scripts/qemu/check_simpleos_arm64_clang_compile.shs` (exit 0)
  - `test/01_unit/os/wm_bf10/bf10_wm_pin_and_evidence_gates_spec.spl`: `4 passed, 0 failed` (`outcome=OK`)
- **Pending QEMU / native build verification:** Execute live ARM64/x86_64 kernel builds (`check_simpleos_arm64_clang_compile.shs`, `check-simpleos-wm-fullscreen-evidence.shs`) with an admitted compiler runtime and verify live `[BOOTSTRAP-PHASE]` / byte-count progress output.

## Fix & Host Verification Status (2026-11-29)

Status: fix-implemented-verification-pending

- **Code fixes:**
  - `src/os/_QemuRunner/os_build_run.spl`: defaulted `SIMPLE_COMPILER_PHASE_PROFILE=1` in `_apply_build_env` / `_build_env_prefix` and emitted explicit zero-output warning (`[build][<arch>] WARNING: native-build produced zero output`).
  - `src/lib/nogc_sync_mut/io/telnet_serial_bridge.spl`: added `rt_stdout_flush()` after `BRIDGE_LISTENING` / `BRIDGE_ERROR` / `BRIDGE_SESSION_DONE`.
  - `scripts/qemu/check_simpleos_riscv_telnet_serial.shs`: switched default `SIMPLE` lookup from hardcoded `simple_seed` to `simple_compiler_select`.
- **Host verification:** `sh scripts/check/check-simpleos-harness-silent-build-contract.shs` PASS (`sh -n` / `bash -n` on all `scripts/qemu/*.shs` + trace/flush contract checks).
- **Pending:** live QEMU kernel build runtime run (no `qemu-system-*` on host).

## 2026-12-08 ARM64 Linux verification (A3-V3)

- **Status:** `wait-verify`
- `sh scripts/check/check-simpleos-harness-silent-build-contract.shs`: PASS.
- `test/01_unit/os/wm_bf10/bf10_wm_pin_and_evidence_gates_spec.spl`: 4/4 PASS (`--mode=interpreter`).
- `test/01_unit/qemu/qemu_settings_and_admission_spec.spl`: 4/4 PASS (`--mode=interpreter`).
- Pending: live aarch64 KVM/QEMU kernel build and compiler-side `rt_stdout_flush()` verification.
