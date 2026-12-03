# IIS and GLPK callback support

## Infeasible subsystems

After a solver proves a model infeasible, call:

```cpp
model.optimize();
const auto iis = model.get_iis();
```

`IIS` lists original model handles in `constraints`, `quadratic_constraints`,
`sos_constraints`, `lower_bounds`, and `upper_bounds`. `minimal` reports whether
the solver proved that removing any listed member makes this subsystem feasible.
An infeasible model can have several distinct IISs; this call returns one.

Gurobi supports every listed member type. CPLEX currently supports linear rows
and variable bounds; it rejects a model containing quadratic or SOS constraints
because its simple conflict API would omit them. Other optimizers use the base
implementation, which throws an explicit unsupported-capability exception.
Calling `get_iis()` before a solve, after an edit, or without proven
infeasibility also throws. The call may perform additional solver work.

## GLPK callbacks

`GLPK::add_callback(...)` accepts the same `CallbackFactory` interface as the
other supported wrappers. At a row-generation point with integer values,
`IncumbentSolution` can inspect the LP point and add lazy constraints. At
fractional points, `InvalidSolution` can add user cuts during cut generation or
submit a heuristic point during the heuristic callback. The wrapper validates
heuristic feasibility before passing it to GLPK, whose native API does not do
that check. Callback exceptions are rethrown after the native solve returns.

GLPK's MIP presolver can finish a model before invoking a callback. The wrapper
therefore disables native MIP presolve when callbacks are present and the user
has not explicitly configured it. An explicit request for presolve with
callbacks is rejected. GLPK does not provide generic callback events for node
loading or pruning through this interface. Pure LP solves do not use its MIP
callback. User cuts submitted during heuristic callbacks are applied at the
next cut-generation event; if no such event occurs, the solve throws instead of
silently dropping them.
