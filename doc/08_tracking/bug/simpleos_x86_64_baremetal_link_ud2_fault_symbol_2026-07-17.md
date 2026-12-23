# SimpleOS: every x86_64 baremetal link broken — `spl_x86_on_kernel_ud2_fault` undefined (2026-07-17)
## Open 2026-09-16 — needs owner triage

Reviewed in the 2026-09-16 bug-ledger normalization pass; no resolution
evidence found in the body. This is bookkeeping, not verification.

**Found by:** release sanity T3 lane (both QEMU x86_64 gates FAIL on this).

## Symptom

```
ld.lld: error: undefined symbol: spl_x86_on_kernel_ud2_fault
>>> referenced by baremetal_stubs.c (_rich_fault_entry)
```

- `scripts/check/check-simpleos-memory-leveling-qemu.shs` → exit 1,
  `memory_leveling_qemu_status=fail reason=kernel-build`
- `scripts/check/check-simpleos-dbfs-root-qemu.shs` → exit 3 (kernel ELF
  `build/os/simpleos_x86_64.elf` missing; cranelift rebuild hits the same link
  error)

## Root cause

Commit `57aca2c5835` (2026-07-17, "chore(wc): session sync" — the C8-CLOSE ud2
fix) added `callq spl_x86_on_kernel_ud2_fault` to `_rich_fault_entry` in
`examples/09_embedded/simple_os/arch/x86_64/boot/baremetal_stubs.c` (~line
15284). The callee is defined only in
`src/os/kernel/arch/x86_64/interrupt.spl:367` via `@export("C")`, and:

1. the memory-leveling gate's staged source set omits `interrupt.spl` entirely;
2. the full-tree build's entry-closure tree-shake discards `@export` functions
   that are referenced only from C objects.

So the C half of the fix landed while the Simple half never survives linking.

## Fix directions (root, pick one)

- Entry-closure/tree-shake must treat `@export("C")` as a root (never shaken) —
  fixes class, not instance; or
- add `interrupt.spl` to the staged source set AND keep-alive the export in the
  full build.

## Staged-source direction FIX (applied 2026-07-18)

**Changes made:**
1. `scripts/check/check-simpleos-memory-leveling-qemu.shs` (lines 41-51):
   - Added `mkdir -p "$STAGE/src/os/kernel/{interrupts,types,scheduler,ipc,log}"`
   - Staged `interrupt.spl` and all its direct dependencies:
     - `src/os/kernel/arch/x86_64/{cpu,trap_runtime,user_entry}.spl`
     - `src/os/kernel/interrupts/{idt,apic,pic,gdt,irq_routing,ports}.spl`
     - `src/os/kernel/types/{task_types,syscall_types}.spl`
     - `src/os/kernel/{scheduler/scheduler,ipc/{ipc,syscall},log/klog}.spl`

2. `examples/09_embedded/simple_os/arch/x86_64/memory_leveling_qemu_entry.spl`:
   - Added `use os.kernel.arch.x86_64.interrupt.{}` to make interrupt.spl
     part of the entry-closure reachable set (forces compiler to include it
     despite entry-closure tree-shake filtering).

**Verification:** Gate still fails on link stage or later; check if link error
`undefined symbol: spl_x86_on_kernel_ud2_fault` is gone and report new first
failure. If tree-shake still drops the exported function despite reachability,
an additional keep-alive mechanism (linker flag or compiler root marker) is needed.

## Related

- `simpleos_native_build_entry_closure_codegen_defects_2026-07-17.md` (C8 chain;
  the ud2-fault fix this call belongs to is boot-verified but uncommitted —
  `simd.rs`/`import_loader.rs` still modified in WC).
- Board-runnable rule violations in both gate scripts FIXED (2026-07-18):
  - Removed `-device isa-debug-exit` from both `check-simpleos-dbfs-root-qemu.shs`
    and `check-simpleos-memory-leveling-qemu.shs`
  - Replaced with real-firmware-proxy pattern: `-serial file:` logging + marker
    detection + timeout-based termination (compliant with
    `.claude/rules/board-runnable.md`)
  - Run-verify deferred (kernel link currently blocked by ud2_fault symbol issue)

## Status (2026-07-18)

OPEN (ud2_fault symbol link issue). Sibling lane fixed board-runnable rule violations in gate scripts (isa-debug-exit removed, real-firmware proxy pattern applied). ud2_fault symbol link remains blocked; class fix (@export tree-shake) or instance fix (staged source + keep-alive) pending.

## Run-verify (2026-07-18)

Gate rerun after the staged-source fix: `undefined symbol:
spl_x86_on_kernel_ud2_fault` NO LONGER APPEARS (0 hits in build.log). The
build now dies with `Terminated` (`reason=kernel-build`) — host contention
(load ~9-10 from parallel bootstrap sessions) starved the native-build until
the gate's budget killed it. Symbol fix plausibly effective; full PASS
verification deferred to a quiet host. isa-debug-exit rework rides the same
rerun and is likewise pending a completed boot.

## Current-source repair (2026-09-21; P1 remains OPEN)

The fetched main branch recorded this specific undefined-symbol bug as closed,
but a later merge removed the C reference to `spl_x86_on_kernel_ud2_fault`
along with its fatal `ud2` handling. The current generic fault handler had
returned to advancing RIP by two bytes. This lane restores the intentional
kernel `ud2` halt and defines a weak C diagnostic fallback in
`baremetal_stubs.c`; a full kernel can still override it with the strong
pure-Simple export. The focused link contract compiles the extracted actual C
handler and fallback, confirms the symbol is defined weakly, then links a
strong replacement and confirms it wins:

```text
sh test/01_unit/os/simpleos_ud2_fault_link_contract_test.shs
ud2_fault_link_contract=pass
```

This is a symbol and fault-path contract, not a completed QEMU boot. P1 stays
OPEN until the actual target kernel links and the guest fault behavior passes.
The full
baremetal translation unit currently fails a standalone Clang compile earlier
on unrelated `HeapHeader.gc_flags`/`BYTE_PACKED` and
`runtime_array_from_abi` errors; the kernel/QEMU gate remains unverified here.
The fix changes neither SOSIX contracts nor providers or callers: it is the
x86_64 interrupt-handler C boundary only.

## Fatal-call ABI repair (2026-09-21)

Astra architecture review found a second defect in the restored fatal path:
`_rich_fault_entry` restores nine scratch registers (72 bytes) before calling
the C `spl_x86_on_kernel_ud2_fault` hook. That changes `%rsp` alignment relative
to the preceding `_rich_fault_print` call. The handler now loads the saved RIP,
reserves one word, and then calls the hook, restoring the SysV AMD64 entry
alignment. The focused contract asserts the load-before-pad ordering and passes:

```text
sh test/01_unit/os/simpleos_ud2_fault_link_contract_test.shs
ud2_fault_link_contract=pass
```

The canonical QEMU gate was attempted with the bootstrap seed but stopped during
native kernel compilation at an unrelated unresolved `VirtioGpuDriver` symbol,
before QEMU launch. A minimal Multiboot fixture linked successfully, but this
host's QEMU `-kernel` path rejects the ELF64 image and the installed GRUB
rescue flow lacks `mformat`; no guest-pass receipt is claimed. P1 remains OPEN.

## Astra safety review follow-up (2026-09-22)

Review found that a fixed eight-byte pad only reproduced the alignment of the
earlier printer call; it did not guarantee the SysV ABI alignment when an
interrupt arrived with the other stack residue. Because the fatal hook is
`noreturn`, the handler now loads the saved RIP and dynamically aligns the
abandoned interrupt stack with `andq $-16, %rsp` before calling C.

The review also found that the two-byte opcode probe could cross into an
unmapped page and recursively fault. The handler now rejects RIP at page offset
`0xFFF` before loading the opcode. Because the shared ISR does not receive the
vector number, that boundary case is ambiguous and fails closed into the fatal
hook. It cannot silently advance past an intentional cross-page `ud2`, and it
cannot trigger #PF/#DF by reading the following page.

The focused contract now marks the extracted ISR as used and checks the emitted
machine code, so its alignment/call assertions cannot pass merely because the
compiler discarded the static function. It also executes the exact extracted
opcode-probe instruction sequence against a mapped page boundary followed by a
`PROT_NONE` page. The boundary must classify fatal without reading across the
page, an ordinary in-page opcode must classify recoverable, and an in-page
`ud2` must classify fatal. The extracted x86_64 sequence runs under user-mode
QEMU on this AArch64 host; deleting the branch around the two-byte load now
faults the harness instead of leaving a vacuous source-token PASS. It remains a
link and host code-generation contract, not QEMU guest-kernel evidence. The
complete focused test passed in 0.11 s wall time with 59,624 KiB maximum RSS.
The new production instructions execute only on an exception path; no
steady-state allocation or hot-path work was added.

TODO(deferred-environment): after Linux bootstrap succeeds, run the x86_64
SimpleOS guest-kernel UD2 scenario in QEMU and retain its serial fault receipt.

**Revalidated 2026-11-02: still plausible because the report title (C fallback and fatal UD2 hook are restored; post-restore SysV stack pad is cove) has no merged fix or passing regression cited in its tracking doc; no merged fix commit with a passing regression is cited in this doc.**

## 2026-11-03 — re-restored after release/1.0 transplant; Windows contract added

`88aac2ffe28` (release/1.0 transplant) rewound `baremetal_stubs.c` and dropped
both the weak `spl_x86_on_kernel_ud2_fault` fallback and the hardened ud2
branch of `_rich_fault_entry` (cross-page guard, SysV `andq $-16,%rsp` pad).
Restored verbatim from `04c8ae5291a^` (lineage of `62f6c8ee638`).

Host proof (no QEMU/VM): `sh test/01_unit/os/simpleos_ud2_fault_link_contract_win_test.shs`
— extracts the real code, cross-compiles `x86_64-unknown-none`, checks
`llvm-nm` ` W ` definition (never ` U `), `llvm-objdump` `cmp $0xb0f`,
`R_X86_64_PLT32 spl_x86_on_kernel_ud2_fault`, `andq $-0x10,%rsp`, and strong
override via `ld.lld -r`. Fails before (missing-weak-fallback), passes after.
Whole TU `clang -c` for x86_64-unknown-none: 0 errors.

Status: fix-implemented-verification-pending. Later (not run here):
1. QEMU real-firmware proxy (OVMF pflash, no `-kernel`):
   `sh scripts/check/check-simpleos-memory-leveling-qemu.shs` — expect the
   `[fault] FATAL: kernel #UD (ud2) trap at rip=` serial line, no fault storm.
2. Board: build the same x86_64 image, boot via UEFI USB, trigger the duck
   dispatch sentinel probe, capture serial transcript (board id + boot path).

Status: closed 2026-12-23 as superseded. `ba5b245` removed the hook and its weak
fallback; every kernel fault now prints one `[PANIC]` line and stops the kernel.
`test/03_system/os/faults/faults.shs` shows this for an invalid instruction
(vector 6) under OVMF at `204b30c`. Evidence:
`doc/08_tracking/evidence/bugclose_s1_2026-12-23.md`.
