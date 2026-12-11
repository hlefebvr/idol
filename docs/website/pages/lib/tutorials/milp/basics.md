\page lib_milp_basics Basics
\brief Model a mixed-integer linear program and solve it with idol.

\tableofcontents

The purpose of this page is to solve a first mixed-integer linear
program (MILP) with idol and interpret its output.
It introduces the four core objects of the library — `Env`, `Model`,
`Var`, `Ctr` — and the factory mechanism used to attach a solver.

A detailed treatment of the modeling layer is given in
\ref lib_milp_modeling, and the optimizer interface is covered in
\ref lib_milp_optimizers.

\section lib_milp_basics_problem A First MILP

Consider the integer program

\f[
\begin{aligned}
\min_{x,y} \quad & -x - 2y \\
\text{s.t.}\quad & -x + y \le 1, \\
                 & 2x + 3y \le 12, \\
                 & 3x + 2y \le 12, \\
                 & x,y \in \mathbb{Z}_{\ge 0}.
\end{aligned}
\f]

Its continuous relaxation admits the unique optimum
\f$(x^\star, y^\star) = (2.4, 2.4)\f$ with value \f$-7.2\f$. The
integer-constrained problem admits the unique optimum
\f$(x^\star, y^\star) = (2, 2)\f$ with value \f$-6\f$.

\section lib_milp_basics_model The idol Program

The following program declares the model, attaches an open-source MILP solver,
and prints the solution.

```cpp
#include <iostream>
#include "idol/modeling.h"
#include "idol/mixed-integer/optimizers/wrappers/HiGHS/HiGHS.h"

using namespace idol;

int main() {

    Env env;
    Model model(env);

    const auto x = model.add_var(0, Inf, Integer, -1, "x");
    const auto y = model.add_var(0, Inf, Integer, -2, "y");

    model.add_ctr(-x +     y <= 1);
    model.add_ctr(2 * x + 3 * y <= 12);
    model.add_ctr(3 * x + 2 * y <= 12);

    model.use(HiGHS());
    model.optimize();

    std::cout << "Status:    " << model.get_status()    << '\n'
              << "Reason:    " << model.get_reason()    << '\n'
              << "Objective: " << model.get_best_obj()  << '\n'
              << "x = "        << model.get_var_primal(x) << '\n'
              << "y = "        << model.get_var_primal(y) << '\n';

    return 0;
}
```

The program prints

```
Status:    Optimal
Reason:    Proved
Objective: -6
x = 2
y = 2
```

The remaining paragraphs walk through its four building blocks.

\subsection lib_milp_basics_env Environment and model

An `Env` owns every optimization object created within it and tracks their
model-specific versions. It must outlive every `Model`, `Var`, and `Ctr`
constructed from it. In practice, one environment per program is sufficient.

A `Model` groups a set of variables, a set of constraints, and an objective
function. Every model in idol is a minimization problem. A maximization
objective is modeled by negating the objective expression.

\subsection lib_milp_basics_vars Variables and constraints

The call `model.add_var(lb, ub, type, obj, name)` creates a variable with
the given lower bound, upper bound, type (`Continuous`, `Integer`, or
`Binary`), objective coefficient, and name. The sentinel values `Inf` and
`-Inf` encode the absence of a finite bound; they are the magnitudes
`±1e20`, not the IEEE infinities, because many external solvers interpret
large finite values as unbounded.

Linear constraints are built directly from the arithmetic operators. The
expressions `-x + y <= 1`, `2*x + 3*y <= 12`, and `3*x + 2*y <= 12` produce
temporary constraint objects; `model.add_ctr` turns each into a `Ctr`
attached to the model.

\subsection lib_milp_basics_solve Attaching an optimizer

Formulating a model and solving it are kept separate. The library provides
*optimizer factories* that store configuration independently of any model —
for instance `HiGHS()`, `GLPK()`, `Gurobi()`, `Cplex()`, or the native
`BranchAndBound<DefaultNodeInfo>()`. The call `model.use(factory)` instructs
the model to construct an optimizer from the factory and bind it to the
model. From that point, `model.optimize()` runs the solver.

Switching to a different solver is a single-line change,

```cpp
model.use(Gurobi());   // commercial, requires a license
model.use(HiGHS());    // open-source, MIT license
model.use(GLPK());     // open-source, GPL license
```

provided that the chosen solver is available at build time. See
\ref solver_configuration for environment variables and build options.

\subsection lib_milp_basics_result Reading the result

After `model.optimize()` returns, the model exposes a solution status, a
termination reason, and the objective and primal values. The status should
always be checked before the primal values are read, because an incumbent
need not exist on termination (for instance, if the time limit expires
before any feasible point is found).

```cpp
if (model.get_status() == Optimal || model.get_status() == Feasible) {
    std::cout << model.get_best_obj() << '\n';
    std::cout << model.get_var_primal(x) << '\n';
}
```

Dual values, reduced costs, rays, Farkas certificates, and the solution
pool are discussed in \ref lib_milp_optimizers_results.

\section lib_milp_basics_status Status and Reason

Two orthogonal enumerations summarize the outcome of a solve.

- `SolutionStatus` describes what is available: a certified optimum
  (`Optimal`), a feasible incumbent without optimality proof (`Feasible`),
  a proof of infeasibility (`Infeasible`), a proof of unboundedness
  (`Unbounded`), the two-way disjunction (`InfOrUnbnd`), or none of the
  above (`Unknown`). The status `Loaded` means that no solve has been
  performed yet.
- `SolutionReason` records why optimization stopped: by proof (`Proved`),
  by a resource limit (`TimeLimit`, `NodeLimit`, `IterLimit`, `MemoryLimit`,
  …), by cycling or numerical difficulties, by user interruption, or for no
  specific reason (`NotSpecified`).

The absence of an incumbent is not a proof of infeasibility. In particular,
`Unknown` never implies `Infeasible`. The combination
`Infeasible / Proved` is the only one that enables a Farkas certificate,
and `Unbounded / Proved` is the only one that enables a primal ray.

\htmlonly
<div class="example">
<div class="example-title">Example</div>
\endhtmlonly

A solve that hits its time limit before finding a feasible point
reports `Unknown / TimeLimit`. A solve that proves no feasible point
exists reports `Infeasible / Proved`. The two outcomes are distinct and
must be tested separately.

\htmlonly
</div>
\endhtmlonly

The following table enumerates every valid combination; any pair not listed
cannot occur.

<table class="markdownTable">
<thead><tr><th>Status</th><th>Valid reason</th><th>Meaning</th></tr></thead>
<tbody>
<tr><td><code>Loaded</code></td><td><code>NotSpecified</code></td><td>The model has not produced a solve result.</td></tr>
<tr><td><code>Optimal</code></td><td><code>Proved</code></td><td>A feasible point is available and optimality is proven.</td></tr>
<tr><td rowspan="10" style="vertical-align:middle"><code>Feasible</code></td><td><code>NotSpecified</code></td><td>A feasible point is available; the optimizer supplied no specific termination reason.</td></tr>
<tr><td><code>TimeLimit</code></td><td>A feasible point is available and the time limit stopped optimization.</td></tr>
<tr><td><code>IterLimit</code></td><td>A feasible point is available and the iteration limit stopped optimization.</td></tr>
<tr><td><code>NodeLimit</code></td><td>A feasible point is available and the node limit stopped optimization.</td></tr>
<tr><td><code>ObjLimit</code></td><td>A feasible point is available and an objective limit stopped optimization.</td></tr>
<tr><td><code>SolutionLimit</code></td><td>A feasible point is available and the solution limit stopped optimization.</td></tr>
<tr><td><code>MemoryLimit</code></td><td>A feasible point is available and the memory limit stopped optimization.</td></tr>
<tr><td><code>Cycling</code></td><td>A feasible point is available and cycling stopped optimization.</td></tr>
<tr><td><code>Numerical</code></td><td>A feasible point is available, but numerical difficulties prevented a proof of optimality.</td></tr>
<tr><td><code>Interrupted</code></td><td>A feasible point is available and optimization was interrupted.</td></tr>
<tr><td><code>Infeasible</code></td><td><code>Proved</code></td><td>Infeasibility is proven.</td></tr>
<tr><td><code>InfOrUnbnd</code></td><td><code>Proved</code></td><td>Only the infeasible-or-unbounded disjunction is proven.</td></tr>
<tr><td><code>Unbounded</code></td><td><code>Proved</code></td><td>Unboundedness is proven.</td></tr>
<tr><td rowspan="9" style="vertical-align:middle"><code>Unknown</code></td><td><code>NotSpecified</code></td><td>No feasible point or proof is available and no specific reason was supplied.</td></tr>
<tr><td><code>TimeLimit</code></td><td>The time limit was reached without a feasible point or proof.</td></tr>
<tr><td><code>IterLimit</code></td><td>The iteration limit was reached without a feasible point or proof.</td></tr>
<tr><td><code>NodeLimit</code></td><td>The node limit was reached without a feasible point or proof.</td></tr>
<tr><td><code>ObjLimit</code></td><td>An objective limit was reached without a feasible point or proof.</td></tr>
<tr><td><code>MemoryLimit</code></td><td>The memory limit was reached without a feasible point or proof.</td></tr>
<tr><td><code>Cycling</code></td><td>Cycling stopped optimization without a feasible point or proof.</td></tr>
<tr><td><code>Numerical</code></td><td>Numerical difficulties stopped optimization without a feasible point or proof.</td></tr>
<tr><td><code>Interrupted</code></td><td>Optimization was interrupted without a feasible point or proof.</td></tr>
</tbody>
</table>

\section lib_milp_basics_next Next Steps

- \subpage lib_milp_modeling covers environments, models, variables,
  expressions, linear/quadratic/SOS constraints, objectives, and
  annotations.
- \subpage lib_milp_optimizers covers optimizer factories, parameters,
  solution access, re-optimization, algorithmic composition, and the
  interface for writing a custom optimizer.
- \ref lib_milp_branch_and_bound introduces the native branch-and-bound
  algorithm.
- \ref lib_milp_branch_and_price introduces the native
  branch-and-price algorithm built on Dantzig-Wolfe decomposition.
