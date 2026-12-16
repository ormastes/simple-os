# Crypto Dual Backend Modes

This guide defines the shared runtime/pure-Simple wrapper policy for algorithms
that can run through both implementations. It is intended to be reused for
crypto, compression, key derivation, and similar runtime-vs-pure library pairs.

Implementation entrypoint:
- `src/os/crypto/dual_backend.spl`

## Modes

### `alpha`

Current default mode. **Fail-closed.**

- Runs both runtime-backed and pure-Simple implementations
- Compares outputs
- On a genuine mismatch (both sides produced output and they differ), aborts the
  process via `rt_exit(70)` (`EX_SOFTWARE`) — it does **not** return to the
  caller. A divergence means one path is compromised or buggy, and returning a
  value would be fail-*open*.
- **Absent-oracle degradation (alpha runtime selection):** if exactly one side is empty (e.g. the runtime
  oracle is stubbed/unavailable), alpha returns the present side and does **not**
  abort. Many callers have no real runtime backend yet (e.g. the typed hash
  layer) and rely on this; only a true both-present divergence halts.
- **Differential verification proof (`dual_backend_verify_both_bytes`):** an absent-oracle fallback MUST NOT be recorded as differential verification. Use `dual_backend_verify_both_bytes` in verification harnesses so `both_ran == true` (both runtime and pure-Simple returned non-empty outputs) and `matched == true` are required before marking parity verified. Benchmark each implementation alone (never benchmark dual-run alpha/beta paths).

Use this while maturing a pure-Simple implementation and proving parity against
the existing runtime-backed path.

The halt cannot be asserted in-process (it would crash the spec file's child
process), so fail-closed behavior is verified out-of-process by a `bin/simple
run` probe that triggers a mismatch and checks the non-zero exit code. See
`doc/08_tracking/bug/alpha_mode_not_fail_closed_2026-06-15.md` (RESOLVED).

### `beta`

Dual-run diagnostic mode.

- Runs both runtime-backed and pure-Simple implementations
- Compares outputs
- Logs a critical diff report with enough information to reproduce the mismatch
- Returns the preferred backend result

Use this when parity work is active and reproduction detail matters more than
failing closed.

### `normal`

Single-implementation production mode.

- Runs only one implementation on the fast path
- Backend preference selects which implementation runs
- Falls back to the other implementation only when the preferred output is empty

Use this after parity is mature enough that dual-run comparison is no longer
needed on the hot path.

## Backend Preference

`DualBackendPreference` chooses which side is preferred:

- `RuntimeFirst`
- `PureSimpleFirst`

`normal` mode uses this directly to decide which implementation runs.

`alpha` and `beta` still execute both implementations, but return the preferred
result when outputs match. In `beta`, the preferred side also wins after a
logged mismatch.

## Dependency Injection

Wrappers should accept an explicit `DualBackendConfig` parameter for dependency
injection, and may also expose a default-config path for convenience.

Recommended pattern:

1. `foo_with_config(..., config: DualBackendConfig)`
2. `foo(...)` delegates to `dual_backend_default_config()`

When the wrapper needs to guarantee that `normal` really runs only one side,
use the `dual_backend_run_*` helpers and pass runtime/pure lambdas. Do not
precompute both outputs and then call a chooser, because that defeats the hot
path policy.

Current reusable surfaces:
- `dual_backend_run_bytes`
- `dual_backend_run_bool`
- `dual_backend_run_u64`
- `dual_backend_run_text`
- matching `dual_backend_choose_*` helpers when the caller already has both
  results available

Useful config helpers:
- `dual_backend_alpha_default_mode()`
- `dual_backend_beta_default_mode()`
- `dual_backend_normal_pure_simple_mode()`
- `dual_backend_alpha_mode(preference)`
- `dual_backend_beta_mode(preference)`
- `dual_backend_normal_mode(preference)`

Legacy compatibility helpers still exist:
- `dual_backend_assert_mode()` -> `dual_backend_alpha_default_mode()`
- `dual_backend_critical_mode()` -> `dual_backend_beta_default_mode()`
- `dual_backend_pure_simple_mode()` -> `dual_backend_normal_pure_simple_mode()`

## First Integration

Reference integration:
- `src/os/crypto/rsa.spl`

This is the pattern to extend to compression, key exchange helpers, signature
families, and other runtime/pure pairs.
