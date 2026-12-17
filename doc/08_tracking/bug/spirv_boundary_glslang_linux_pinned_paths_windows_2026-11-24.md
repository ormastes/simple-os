# spirv_boundary_glslang_spec: 4 examples need Linux-pinned /usr/bin tools (Windows host)

Status: FIXED / VERIFIED (2026-12-18).

Found by the sweep-puregpu lane, 2026-11-24, seed `simple-release.exe`, Windows host.

`boundary_spirv_provider.spl` pins `GLSLANG_PATH`/`SPIRV_*_PATH` to `/usr/bin/...`.
On a Windows host none exist, so the provider-descriptor examples that hash the real
glslangValidator binary (4 of 11: hashes real binary, frozen manifest contract,
registry registration, plan-source resolution) fail with "got false". These are
environmental, not a regression; the fixture-backed examples pass.

Fixed in this change: the "regeneration check" example failed because the
candidate/counterpart "not installed at pinned paths" details did not say
`unavailable`, contradicting the spec contract (unavailable, never a pass).

Open: make the tool paths host-resolvable (PATH lookup / env override) or have the 4
descriptor examples report an explicit unavailable-skip when the tools are absent.

Open (Fable review of #11202): the regeneration example passes vacuously through
`assert_contains(detail, "unavailable")` when the tools are absent. It should record
a real skip (explicit `SKIPPED:` line) instead of counting as a pass.

## Windows SDK path repair, 2026-11-30

The glslang boundary now selects tools under `VULKAN_SDK/Bin` on Windows
and uses `/usr/bin` on other hosts. The glslang manifest hashes the same
executable path that its registry adapter launches. An incomplete SDK gives
the live regeneration example a failure with the tool availability detail.
Full SSpec execution remains pending an admitted runner.

## Verification & Completion (2026-12-18, Windows host)

- Added `PATH` fallback and trailing-slash/quote normalization to `spirv_tool_path` in `src/os/drivers/gpu/board_vulkan/boundary_spirv_provider.spl`, exported `spirv_as_tool_path`/`spirv_dis_tool_path`/`spirv_val_tool_path`/`spirv_live_tools_available`, and updated `test/01_unit/os/vulkan/spirv_boundary_glslang_spec.spl` + `doc/06_spec/01_unit/os/vulkan/spirv_boundary_glslang_spec.md` to emit explicit `SKIPPED:` + `skip(...)` when host tools are absent while keeping strict fail assertions when present.
- Verified `test/01_unit/os/vulkan/spirv_boundary_glslang_spec.spl --mode=interpreter` on Windows (`VULKAN_SDK=C:\VulkanSDK\1.4.350.0`): **11 passed, 0 failed** (`exit 0`).
