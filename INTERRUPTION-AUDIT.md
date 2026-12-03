# External-solver interruption (TODO 15)

## Implemented paths

| Wrapper | Mechanism | Repeated solve behavior |
|---|---|---|
| Gurobi | `Optimizer::terminate()` calls native `GRBterminate`; callback termination uses the same path. | The existing callback regression now optimizes again after termination. |
| CPLEX | The optimizer owns a `volatile int` flag installed with `CPXsetterminate` for every solve, including runs without user callbacks. Callback termination sets that same flag. | Flag resets before each solve, then checks the common atomic request so an in-flight cancellation is not lost. An otherwise unspecified native abort is reported as `Interrupted` when idol requested termination. |
| HiGHS | Registers simplex, IPM, and MIP interrupt callbacks when present in the loaded library; callbacks read the common atomic request. | The callback explicitly sets or clears native `user_interrupt`, so an interrupted run does not contaminate the next solve. Missing callback symbols are reported when termination is requested. |
| GLPK | The MIP callback reads the common atomic request and calls `glp_ios_terminate`. A request during the root LP prevents entry into the subsequent MIP solve. Pure simplex interruption raises an explicit exception. | No separate request flag can be reset after the solve starts; the common flag resets before each optimize call. |

The common optimizer termination flag is atomic so algorithm loops can observe a request from another thread without racing on a plain `bool`.

## Native limits and remaining validation

- GLPK's public simplex API used here has no per-iteration user interrupt callback. Pure LP cancellation is rejected explicitly. For a MIP, a request during `glp_simplex` is observed after that root LP call returns; tree cancellation is cooperative at callbacks.
- HiGHS callback support is optional for runtime-loaded older libraries; interruption fails explicitly if these native symbols are missing. The registered callback types cover simplex, IPM, and MIP, but not every possible newer HiGHS algorithm.
- The shared external-thread MILP fixture requests cancellation on all four wrappers, checks `Interrupted`, validates a retained incumbent and its bound whenever present, and solves again without a stale interruption. Callback tests separately exercise termination and reoptimization for Gurobi, CPLEX and GLPK. The fixture is deterministic, but native search timing may determine whether an incumbent has appeared when cancellation occurs.
- No signal-based or thread-killing cancellation is used. Solver handles must outlive the solve and the request; callers must join the optimization thread before destroying or changing the model.
