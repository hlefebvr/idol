# External-solver interruption (TODO 15)

## Implemented paths

| Wrapper | Mechanism | Repeated solve behavior |
|---|---|---|
| Gurobi | `Optimizer::terminate()` calls native `GRBterminate`; callback termination uses the same path. | The existing callback regression now optimizes again after termination. |
| CPLEX | The optimizer owns a `volatile int` flag installed with `CPXsetterminate` for every solve, including runs without user callbacks. Callback termination sets that same flag. | Flag resets before each solve; callback regression optimizes again. |
| HiGHS | Registers simplex, IPM, and MIP interrupt callbacks when present in the loaded library; `terminate()` sets an atomic request read by those callbacks. | Request resets before each solve. Missing callback symbols are reported when termination is requested. |
| GLPK | The MIP callback polls an atomic request and calls `glp_ios_terminate`. A request during the root LP prevents entry into the subsequent MIP solve. Pure simplex interruption raises an explicit exception. | Request resets before each MIP solve. |

The common optimizer termination flag is atomic so algorithm loops can observe a request from another thread without racing on a plain `bool`.

## Native limits and remaining validation

- GLPK's public simplex API used here has no per-iteration user interrupt callback. Pure LP cancellation is rejected explicitly. For a MIP, a request during `glp_simplex` is observed after that root LP call returns; tree cancellation is cooperative at callbacks.
- HiGHS callback support is optional for runtime-loaded older libraries; interruption fails explicitly if these native symbols are missing. The registered callback types cover simplex, IPM, and MIP, but not every possible newer HiGHS algorithm.
- The existing Gurobi and CPLEX callback regressions test interruption and reoptimization. Basic wrapper tests for all four backends pass. A deterministic external-thread cancellation test for HiGHS/GLPK and retained incumbent/bound checks on mid-solve interruption remain to be added before claiming complete TODO 15 validation.
- No signal-based or thread-killing cancellation is used. Solver handles must outlive the solve and the request; callers must join the optimization thread before destroying or changing the model.
