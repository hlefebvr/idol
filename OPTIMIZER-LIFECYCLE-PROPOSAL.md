# Optimizer edit and state lifecycle (TODO 14 proposal)

Status: approved. The common result guard, selected edit preflights, and focused
reoptimization regressions are implemented. The capability boundaries and remaining
limits below describe the current checkout; they do not grant new edit support.

## Active edit capability inventory

| Optimizer | Active edits maintained | Rejected before mutation | Remaining boundary |
|---|---|---|---|
| GLPK, HiGHS wrappers | Linear variable/row edits and objective, bound, RHS, type, and matrix updates through lazy native updates | Quadratic constraints, SOS constraints, and quadratic objectives | Backend-native errors can still occur during update; no universal preflight for solver-specific limits. |
| Gurobi, CPLEX wrappers | The same linear edits, plus quadratic objectives and quadratic/SOS constraint additions/removals | Unsupported native operations are reported by the wrapper | Capability is conditional on the loaded native solver and model class. |
| Osi wrapper | Existing linear variable/row operations through its native hooks | Quadratic constraints, SOS constraints, and quadratic objectives through the common lazy-wrapper check | Native Osi backend capabilities vary. |
| JuMP/Coluna wrappers | No active model edits are advertised | All active edits; quadratic/SOS model classes also fail the common build preflight | Their update hooks are not implemented. |
| BranchAndBound without presolve | Edits are forwarded to existing node relaxations; the next solve resets tree and incumbent state | An existing child relaxation's explicit preflight rejection | Before the first relaxation exists, a child-specific limitation may be discovered only at build/solve. |
| BranchAndBound with presolve | Parent edits invalidate the presolved snapshot and dependent state; it is rebuilt once from the current parent on the next solve | Model-level validation and presolver-specific checks where available | The old child is intentionally not used to approve/reject edits to the new presolved model. |
| DantzigWolfeDecomposition | Master linking-row add/remove, supported bound changes, direct-variable objective changes, linear objective replacement, and objective constant | New variables, new subproblem rows, structural coefficient/RHS/type changes, decomposed-variable objective changes, and quadratic objectives | Pool and column invalidation under broader structural edits belongs with TODO 18; unsupported edits remain rejected. |
| PADM | Existing variable type and bound updates | Other active model edits | Broader reformulation maintenance needs a separate mathematical contract. |
| LambdaOptimizer | Coefficient, bound, type, and objective notifications clear its stored result for the user callback to recompute | Adding or removing variables or constraints | Its callback is responsible for solving the edited model at the next optimize. |
| Robust column-and-constraint generation | No active model edits are advertised | All active edits | Its modification hooks remain unimplemented; edits require a separate algorithmic contract. |
| Bilevel reformulation optimizers | Existing implementations generally discard their derived model on a parent edit and rebuild lazily | Transformations that explicitly reject a model class | Full per-transformation edit and result-mapping validation remains separate from this core lifecycle pass. |

The public `Model` result guard reports `Loaded`/`NotSpecified`, sentinel bounds,
and unavailable point/certificate getters after an accepted edit. A rejected edit
leaves the previously solved model and its results available. Replacing a complete
row or column validates its referenced objects before mutation. Replacing a column
updates the actual column representation in column-oriented storage. Repeated
pending variable/row updates are coalesced in the lazy wrapper; matrix entries
still use the existing immediate native update path.

Attaching a wrapper now rejects an unsupported initial quadratic objective or
quadratic/SOS constraint during build. Dantzig-Wolfe rejects those unsupported
initial model classes too. If building a replacement optimizer fails, Model::use
restores the previous optimizer, factory and result-availability state instead
of leaving a half-built optimizer installed.

## Observed behavior

| Component | Current edit path | Main gap |
|---|---|---|
| Native LP/MIP wrappers | `OptimizerWithLazyUpdates` queues object, row, matrix, and objective changes; `update()` flushes them | Result queries after an edit need an explicit stale-result rule, and support varies by backend and model class. |
| BranchAndBound without presolve | Forwards edits to existing relaxations | Node, incumbent, and certificate state must be cleared consistently before a new solve. |
| BranchAndBound with presolve | Invalidates the presolved snapshot and rebuilds from the original model at the next solve | Keep this coalesced behavior; rebuilding for each edit would defeat batching. |
| DantzigWolfeDecomposition | Maintains bounds and selected objective changes in its formulation; many row, type, and matrix edits throw | Existing generated points/rays and pool entries may become invalid after a structural edit. |
| PADM | Propagates selected variable changes; many other edits throw | Its reformulation, subproblem solutions, and objective information need an invalidation policy. |

## Proposed contract

1. A successful model edit invalidates all exposed solution, bound, dual, ray, and Farkas data from the preceding solve. Before the next optimize, `get_status()` reports `Loaded`, `get_reason()` reports `NotSpecified`, and point/certificate getters throw. Configuration survives. Sentinel best objective/bound values follow the existing unsolved convention for minimization.
2. The model and optimizer agree on each edit's support **before** the model commits it. An unsupported edit raises an exception without leaving the model changed and optimizer stale. This requires inspecting the current notification order and adding a preflight hook only where necessary.
3. Keep three implementation choices: native incremental update for a local edit; invalidate only the dependent derived state when possible; otherwise mark the derived representation dirty and rebuild once, lazily, from the current parent model. Never rebuild once per edit in a batch.
4. B&B with presolve retains its current fresh-parent rebuild. Without presolve, retain incremental relaxation updates while clearing tree and incumbent state at the next solve boundary.
5. Dantzig--Wolfe retains valid columns only when the edit preserves their block feasibility and coefficients. A changed pricing row, variable type, or decomposition annotation invalidates affected generators and their pool representation; it may require a full formulation rebuild. Bound changes use the existing homogeneous ray and point validity rules. Do not silently retain a column under a changed mathematical meaning.
6. PADM keeps supported variable updates; unsupported structural edits remain explicit exceptions until reconstruction and solution mapping are specified.
7. Unsupported quadratic, SOS, and decomposition edits remain explicit. This task does not grant blanket support by rebuilding.

## Public use and migration

```cpp
model.use(optimizer_factory);
model.optimize();
const double old_objective = model.get_best_obj();

model.set_ctr_rhs(capacity, new_capacity);
// Old primal values and certificates are now unavailable.
model.optimize();
const double new_objective = model.get_best_obj();
```

No new factory or optimizer type is proposed. The behavior change is that queries between an edit and the next
solve cannot expose the preceding solution. Callers relying on that stale state must save the point explicitly
before editing. Unsupported edits should fail before mutation rather than leave a partially changed model.

The invariant is that every exposed feasible point satisfies the current parent model, and every exposed bound or
certificate applies to that same model version. A transformed or restricted model result cannot be reused after a
parent edit until its mapping and mathematical validity have been re-established.

Alternatives considered: eagerly rebuilding on every edit would cause repeated work during batches and discard
useful solver state; silently preserving all results would expose stale or mathematically invalid values. A single
lazy rebuild after coalescing affected edits preserves both correctness and the current incremental paths.

## Staging and verification

- Stage 1: document a backend-by-edit capability matrix and enforce stale-result behavior in the common model/optimizer boundary. Test edits between two solves, and queries immediately after edits.
- Stage 2: test each currently supported wrapper edit against a fresh equivalent model, including batches, removals, objective constant, and repeated solves. Preserve lazy batching.
- Stage 3: cover B&B with and without presolve, including incumbent, cut, node, dual, and ray invalidation.
- Stage 4: define and implement Dantzig--Wolfe column/pool invalidation together with TODO 18; coordinate node-level behavior with TODO 20. Until then, reject edits that cannot be maintained safely.
- Stage 5: apply the same analysis to PADM and other reformulations without changing their mathematical guarantees.

The Dantzig--Wolfe regression checks that a linking cut and a compatible bound
preserve an active ray column. Branch-and-bound with presolve still rebuilds its
presolved snapshot after a parent edit; a generic way to retain transformed
columns across bound changes requires valid forward bound mappings for every
presolver, including variable elimination. That is not established by this
change. Other backends still use the default preflight hook, so an optimizer
that throws from a notification after mutation remains an open exception-safety
case. The model-level result guard nevertheless prevents exposure of prior
solution data after such an edit.
