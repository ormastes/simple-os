# SimpleOS userland and library architecture

This design implements the [completion plan](../03_plan/os/simpleos_userland_and_library_completion_plan.md). Profile names and receipt fields below are proposed integration contracts. Build on the existing shell, SimpleBox, SDK runtime families, VFS, package management and loader.

## Call path and provider model

```mermaid
flowchart TD
    A["Shell or installed command"] --> B["Command contract and argv parser"]
    C["App or SDK consumer"] --> D["Shared capability API"]
    B --> D
    B --> E["Explicit external provider"]
    D --> F["SOSIX and SimpleOS adapters"]
    D --> G["Hosted OS adapters"]
    E --> H["Package and process launcher"]
    H --> F
    H --> G
    F --> I["VFS, process and device services"]
    J["Build and installed receipts"] --> K["Simply catalog"]
```

| Boundary | Design |
|---|---|
| Command identity | A versioned command contract owns canonical ID, executable name/aliases, profile set, options, I/O semantics, test references, provider and owner. Derive `--list`, package aliases, docs and release inventory from one declaration per provider. Existing SimpleBox dispatch owns its current applet list until migrated through tests. |
| Shared behavior | Command parsing and presentation delegate to a pure or streaming library contract. Shell builtin integration calls the same implementation where semantics agree. Keep shell-only state mutations in the shell and have scripts explicitly opt into any richer UX. |
| I/O and process | Use existing SOSIX, VFS and runtime boundaries. Read/write through handles with cancellation and explicit status, resolve paths against declared caller authority, and track descriptor ownership across spawn/redirect. Snapshot process and device APIs return typed records with bounded iterators. They serve CLI, GUI and test fixtures. |
| Portable ABI | SDK maintains exported API and ABI versions, target libc/libc-profile, CRT and sysroots, SFFI bindings, ownership/lifetimes, errno/status and OS capability queries. Introduce ABI features by actual port dependency. Reuse compatible C/Rust libraries through a bounded stable boundary or a packaged subprocess. |
| Provider state | Use existing ownership and record `native-simple`, `ported-native`, `hosted-provider` or `inapplicable`, plus a separate release/blocked state. An installed profile selects a specific provider version. Host delegation is visible and scoped to a hosted profile. Availability varies by target, filesystem and privilege. |
| Program launch | Build target-specific payload and receipt, stage bytes and alias records, verify resolution inside the installed image, and use the existing authenticated guest loader as the execution boundary. Keep the current manifest's promotion rules. Install recipes record release, ABI and executable identity, with the prior generation available for rollback. |
| Evidence | Generate one machine-readable result per scope with raw report links. The Simply importer joins immutable owner, revision and fixture identities to the relevant catalog row, while site generation computes presentation and counts. |

Disposition, provenance and usability are independent. For example, a mature hosted tool can satisfy a hosted workflow while guest execution is blocked. The exokernel/capability boundary stays in the authorized service and guest launcher. A multi-call binary can share parsers and code without broadening authority for any invocation. Complex external programs carry audited runtime dependencies and receive only the capabilities of their installed role.

## `grep` compatibility contract and developer search

- Implement the current fixed-string path first as a streaming byte matcher that handles short reads, NUL and non-UTF-8 input. Unify line buffering, filename rendering and diagnostics across regex modes. Preserve exit 0 for a match, 1 for no match and 2 for an error under GNU behavior, including GNU `-q` early success. Cover text and binary policy, file/line/byte prefixes, multiple patterns, context, recursive file policy, stdin and file lists, signal and write errors.
- Add fixed, POSIX BRE and POSIX ERE semantics with C-locale byte behavior and documented UTF-8 locale behavior. Pin regex oracle versions and cover match selection, long lines and resource errors. Add an explicit PCRE2-backed `-P` mode only where the profile and binding are qualified.
- Offer ripgrep-style developer search as `rg` through a qualified port or a separate Simple command profile. Use ignore files and parallel traversal only in that profile or under explicit flags. Use ugrep as an additional reference for archive search and other advanced modes. Benchmark matching modes and filesystem scope with equivalent filters and output.
- Keep worker count, descriptor count and buffered bytes bounded. Permit whole-record operations through a documented limit or a compatible spill strategy. Report failures without silently truncating matching/output.

## `ls` compatibility contract and interactive listings

- Start with GNU-compatible filename/metadata access, sorting, output modes and diagnostics. Cover `-a/-A`, `-l`, `-d`, recursion, time/size sort, reverse, inode and blocks, symlink policies, color/quoting, timestamp rendering and status 0/1/2 for the relevant GNU cases. Test C-locale byte ordering, supported locale collation, raw filename bytes, coincident timestamps, overflow and disappearing files.
- Use the GNU command as compatibility oracle and the Ubuntu-pinned uutils provider to check Resolute behavior. Use eza for separately named rich tree/icon/Git views. Provide machine consumption through an explicit format or library call with a versioned schema.
- Stream directory entries for modes that do not sort or need global layout. Share metadata results and request expensive stat/account/XAttr data only for selected output modes. Bound memory for sorting through a defined spill or a tested resource policy. Complete parity fixtures before performance promotion.

## SDK library expansion

| Library contract | Required semantics and consumers | Verification |
|---|---|---|
| Bytes, streams and CLI | Bounded buffering, partial reads/writes, EPIPE, cancellation, raw filename bytes, diagnostics and status. Used by SimpleBox, shell, media and archive tools. | Chunk boundaries, pipes, terminal versus redirection, interrupted streams, resource limits and stable byte output. |
| Files, filesystem and storage | Relative handles, link and metadata semantics, directory walks, permissions, identity→name, atomic changes, durability, filesystem capabilities and sparse files where supported. Used by file utilities, Finder, disk tools and installer. | Differential filesystem snapshots; missing permissions and paths; FAT32, DBFS and NVFS capabilities; disk-full, rename interruption and observed persistence after reboot. |
| Process, terminal and system data | Spawn/wait/status, signals/jobs, fd inheritance, environment, PTY/termios, clocks, accounts and typed process snapshots. Used by sosh, smux, proc tools, installers and supervisors. | Exit and signal behavior, closed descriptors, pipe draining, foreground/background separation, interrupted jobs and system snapshots under load. |
| Text, Unicode and formats | Streaming regex, locale/collation, terminal width/quoting, UTF-8 plus byte modes, JSON/CSV/SDN, versioned parsers. ICU/PCRE2 only through explicit qualified providers as appropriate. | Oracle fixtures across C and a pinned UTF-8 locale, invalid encodings, Unicode edge cases and bounded parser workloads. |
| Archives, compression and backup | Shared APIs for tar/zip/gzip/xz/zstd, permissions and extended metadata, reproducible archive modes, bounded decode and restoration. Mature libraries where formats are already maintained. | Golden interoperability, malformed inputs, expansion limits and clean restore with independent content/metadata comparison. |
| Network and services | DNS/resolver and sockets, timeouts, CA/HTTP/TLS through maintained providers, local IPC, service lifecycle/time/logging and policy-aware configuration. Reuse existing audited protocol and crypto libraries. | Reference implementations, version/cipher configuration checks through established libraries, offline/name failure, reconnect and controlled service restart. |
| Packaging and ABI | Portable artifact identity, versions, lock/dependency graph, SPM, transaction journal, rollback/cache, signatures through maintained libraries and SDK/host compatibility metadata. | Independent clean install/uninstall, interrupted update with recovery, absent dependencies, offline restore, linkage and versioned symbol checks. |
| UI, graphics, media and DB | UI/terminal/graphics/device APIs, accessibility and printing, image/audio/video formats and clock/sync, relational DB boundary and durable backups. Reuse product contracts and maintained codec/database providers. | Product reference projects or workloads, app keyboard navigation, codec conformance, A/V timing, database durability, and independently verified export. |

For each public library, maintain a target and runtime-family support table, documented value/handle ownership, errors and thread/cancellation behavior, build-time feature discovery and a minimal external consumer. Verify source and binary compatibility where publicly promised. Add monolithic dependencies only to the profiles that require them. Use upstream release and license metadata per version, record transitive SPDX identifiers and notices, and keep provider/source digests and an update owner in the package manifest. Resolve system package compatibility flags independently from licensing.

## Qualification, robustness and performance

1. Pin provider and oracle versions, reference image, locale, filesystem, command set, corpus and expected stdout/stderr/exit/status/side effects. Baseline POSIX behavior, selected GNU extensions and distro-specific alternatives separately.
2. Run unit and property tests, then differential and regression suites, then an installed-image or hosted-package workflow. Include ordinary-user and denied operations, long/raw names, binary and malformed input, Unicode, limits, partial I/O, signal exit, disk-full, interrupted install, upgrade and rollback.
3. Ship a receipt containing source and SDK revision, provider/package/binary digests, target and ABI, image/filesystem/mount identity, invocation type, fixture/oracle digests, counts including skips, raw logs, performance and qualification timestamp. Existing signed catalog policies still control installed guest launch. Profile release requires all declared required cases passing, zero unexplained skips, independently verified outputs and recovery.
4. Separate process cold start, warm workload and end-to-end time. On the pinned x86-64 reference runner use at least five warmups and 30 randomized comparable measurements, then publish p50, p95, peak RSS, throughput, bytes in/out and the runner/load configuration. Compare like-for-like I/O, flags, locale, CPU and filesystem. Record bare metal, QEMU/KVM and QEMU/TCG as separate lanes.

| Proposed starting budget | Scope |
|---|---|
| Tiny hosted command startup p95 ≤ 25 ms and within 10 ms of the matching upstream baseline | Direct invocation on a pinned Linux x86-64 reference host. Use a terminal-independent small fixture. |
| Warm `grep` and `ls` workload p95 ≤ 2× corresponding upstream time, with a 1.25× tuning target for agreed hot cases | Record success after semantic conformance. Add independent large output, small file and cold-cache cohorts. Compute ratio on equivalent runs. |
| `grep` peak RSS ≤ 64 MiB on a documented 10 GiB streaming corpus. `ls` peak RSS ≤ 128 MiB on a documented 100k-entry sort corpus | File/content shape, output sink and locale are pinned. Test long-record and large-directory policy separately. |
| >10% regression requires repeated confirmation, fix or a documented exception | Apply by qualified target and workload relative to its last comparable run. Set guest, desktop and server resource and responsiveness budgets from their own P0/P1 baseline. |

These numbers are proposed gates pending baseline runs. Record every measured result with its cohort and avoid deriving application fidelity or memory claims from source presence.

## Packaging and catalog integration

Keep one SDK and the current repository ownership. SimpleBox remains in SimpleOS with separately installable target profiles if consumer workflows justify those packages. Ship rescue payload via the native image recipe and expose supported downloadable archives through SPM and release manifests. Select upstream supersets as optional ports. Use temporary co-installable provider names in migration, test existing installed command paths and preserve package generations for rollback.

Use Simply's work package tracker and existing evidence grades. Add per-requirement evidence under a versioned import with existing scoped grades E0 through E5. Keep the current project-proof collector pin independent. Use its existing download sync for any future release, without promoting an archive merely because its Git source is listed.

[GNU grep manual](https://www.gnu.org/software/grep/manual/grep.html) · [GNU Coreutils manual](https://www.gnu.org/software/coreutils/manual/coreutils.html) · [uutils](https://uutils.org/coreutils/) · [ripgrep](https://github.com/BurntSushi/ripgrep) · [eza](https://github.com/eza-community/eza) · [PCRE2 licensing](https://www.pcre2.org/project/licence/) · [SimpleOS primary manifest](../07_guide/platform/simpleos/simpleos_primary_tool_manifest.md)
