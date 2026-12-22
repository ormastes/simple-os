# hosted_wm_http_job_provider_missing_in_c_runtime_2026-12-22

**Status:** OPEN (P2)

The window manager cannot link natively: rt_browser_http_job_* exist only in the Rust runtime.

Local windows and browser windows load page resources through six functions: rt_browser_http_job_start_public_limited, _poll, _take_response, _take_error, _cancel and _free. The only implementation is, in ormastes/simple, src/compiler_rust/runtime/src/value/net_http_job.rs. The C runtime that pure Simple native builds link on every platform has none, so the window manager does not link. A self-check there, src/runtime/test/rt_browser_http_job_provider_selfcheck.c, already describes the expected behaviour.

Code: `hosted/hosted_web_content_session.spl:56`.

## Evidence

Measured on x86_64-pc-windows-gnu with rc.71: a program that references the functions fails with `ld.lld: error: undefined symbol: rt_browser_http_job_start_public_limited` and the other five.

## Fix

A real provider in the C runtime. A value that means "no network" would hide the gap. Local test builds use an uncommitted trap that stops the process when one of the functions is called; pages without network resources never call them.

Shard: `db/hosted_wm_http_job_provider_missing_in_c_runtime_2026-12-22.sdn`.

Original record: https://github.com/ormastes/simple/blob/f55cebea905d9d4a98334f5b396757ce57f8f0c1/doc/08_tracking/bug/hosted_wm_http_job_provider_missing_in_c_runtime_2026-12-22.md

The missing functions belong to the C runtime in ormastes/simple and the fix is tracked there. This record covers the effect on the hosted window manager.
