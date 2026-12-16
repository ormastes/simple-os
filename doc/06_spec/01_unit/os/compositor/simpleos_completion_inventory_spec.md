# SimpleOS Completion M0 Inventory Verification

**Source Spec:** [simpleos_completion_inventory_spec.spl](../../../../test/01_unit/os/compositor/simpleos_completion_inventory_spec.spl)  
**Requirements:** `REQ-SOC-001`, `REQ-SOC-003`, `REQ-SOC-020`, `NFR-SOC-010`  
**Status:** Complete (`0 stubs`)

## Overview

Verifies that all Wave `SOC-W0` SimpleOS completion plan, Carbon review/replan,
research, requirements, architecture, GUI/TUI/detail design, system test plan,
agent task breakdown, and machine-readable M0 SDN inventory artifacts exist and
remain structurally aligned with repository SPipe rules.

## Scenarios

1. **Wave `SOC-W0` Artifact Presence:** Confirms all 13 planning, research, requirements, architecture, design, test-plan, task, and SDN files exist on disk.
2. **Inventory Coverage:** Parses `doc/03_plan/release/1.0.0/simpleos_completion_inventory_2026-12-14.sdn` and asserts presence of `OS-01..04`, `WM-01`, `SYS-01`, `NET-01`, `APP-01`, `C0/C1/C2/H1/V1`, `W0..W6`, `TLA-SOC-01..02`, `LEAN-SOC-01`, and `M0..M5`.
3. **Layout & Carbon Governance:** Confirms `SOC-1..SOC-12` and `SOC-W7` in the Carbon replan and `0` `*_spec.spl` files under `doc/06_spec/`.
