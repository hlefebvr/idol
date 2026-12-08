# idol — instructions for coding agents

idol is a C++20 mathematical optimization library. Its priorities are mathematical correctness, interoperability, readable code and measured performance. The maintainer is the architect. Inspect the current checkout and neighboring code before editing; existing code shows conventions but does not prove correctness. Read `SKILLS.md` and the relevant skill for substantial work.

## Design and lifecycle

Use existing modeling, factory, optimizer, strategy and transformation abstractions. Complete optimizers should be usable through `Model::use()` where mathematically compatible. Keep public factory configuration separate from model-bound mutable state; cloning must preserve ownership and isolate that state. Inject subordinate optimizers through factories, declare required capabilities, and reject unsupported combinations clearly. Keep solver-specific behavior in wrappers.

`Env` owns object identities and versions and must outlive their users. Read model properties from the correct model version, never infer identity from names or local indices, and map introduced objects explicitly. Mutate models through their APIs so notifications remain valid. Respect ownership and lifetimes of factories, callbacks, references and native handles.

Support the optimizer lifecycle and applicable model edits. Maintain affected internal state incrementally where practical; otherwise invalidate and rebuild lazily. Reset transient state before repeated solves. Never expose stale primal, dual, bound, ray or certificate results after a solve or edit.

## Mathematical correctness

For substantial algorithms, state the problem class, assumptions, objective sense, exact or heuristic guarantee, valid bound derivation and termination proof. Read available mathematical references; do not invent missing semantics.

An incumbent must be feasible in the original problem. A bound must be valid there too; a restricted master, heuristic pricing result or incomplete separation alone does not provide a proof. Translate objective constants, signs, mappings and certificates correctly. Distinguish no solution from proven infeasibility, and no finite bound from proven unboundedness. Report `Optimal` only with its required proof. Preserve valid results on early termination.

Use configured feasibility, integrality, optimality and gap tolerances; sparsity tolerance is not a proof tolerance. Use `idol::Inf` and its helpers instead of assuming IEEE infinity. Reject unsupported result queries rather than fabricating values. Do not introduce arbitrary big-M values or weaken guarantees for a passing test.

## Resources and code

Explicit factory settings take precedence over `Env` defaults; runtime settings control the instance. Respect the parent's remaining resource budget while preserving a child's explicit per-solve limit when tighter. Do not silently override child tolerances, solver settings or logging; propagate only when semantically appropriate. Account for cancellation and thread budgets.

Write algorithms so their mathematical steps remain visible. Follow neighboring C++ style and use small, meaningful functions. Keep comments for non-obvious mathematics, ownership or performance decisions; preserve existing author comments. Favor the simplest correct implementation. Claim performance gains only after controlled measurements.

## Scope and evidence

This team develops only the `idol` repository. Treat `idol-benchmark` and other sibling repositories as read-only sources of evidence. Do not edit, stage, commit, push or publish anything in them, including benchmark runners and results. Implement library fixes and focused tests in `idol`; report any benchmark-side change needed to the maintainer. A request to "commit and push" while working on `idol` applies only to `idol`, even when the investigation used a sibling repository. Work in another repository requires an explicit change of team scope from the maintainer.

Make directly related changes and tests. Ask before breaking public APIs, changing established defaults, adding dependencies, redesigning core abstractions or materially changing guarantees. Preserve unrelated uncommitted work. Do not commit, push or publish without authorization. Report unrelated defects separately.

Run focused builds and deterministic tests that check results, feasibility, bounds, statuses and repeated solves where relevant. Check composition and independent reference formulations when appropriate. Keep large scientific campaigns in the external benchmark repository. Report exact commands and outcomes, skipped checks and remaining risks; distinguish local tests from external validation.
