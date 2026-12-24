# file_io_spec.spl uses functions that SdnDocument does not have

- Severity: P3. Status: open. Found 2026-12-24 by reading.

`test/03_system/os/file_io_spec.spl` calls `SdnDocument.from_file(path)` nine
times and expects a `Result` with a loaded document. It also uses
`SdnDocument.parse` and the methods `get`, `set`, `is_modified`, `to_json` and
`write_file`.

In the library (`src/lib/common/sdn/document.spl`) `from_file(path, v)` takes a
second argument, a value that is already parsed, and returns no `Result`. The
others do not exist.

The Rust seed is about to refuse a call without a required argument, so the
spec will then not compile. To repair it, write it on the SDN functions that
exist, or give the library these functions first.
