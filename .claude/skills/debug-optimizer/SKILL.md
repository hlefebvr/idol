---
name: debug-optimizer
description: Diagnose incorrect optimization results, bounds, crashes, stale state or numerical regressions.
---

# Debug optimizer

1. Reproduce the failure on the smallest model that preserves it. Record revision, backend, settings, seed, expected result, actual status/reason and logs.
2. Check original-space feasibility, objective and bound validity against an analytic solution or independent formulation. Substitute compatible wrappers or strategies to locate the failing layer.
3. Trace model identity, updates, factory copies, reset, nested settings and result translation. Compare an edited repeated solve with a fresh equivalent model; use a debugger or sanitizer for crashes where useful.
4. Test a specific root-cause hypothesis before changing code. Add a regression that fails before the fix if practical. Do not mask errors by loosening tolerances, discarding certificates or changing convergence criteria.

Report the reproduction, cause or remaining uncertainty, fix and test evidence.
