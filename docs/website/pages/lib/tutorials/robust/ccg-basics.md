\page lib_robust_ccg_basics CCG (1/4): Robust Facility Location, End to End
\brief Model a two-stage robust MILP and solve it with column-and-constraint generation.

\tableofcontents

The purpose of this page is to solve a two-stage robust mixed-integer
linear program with idol's column-and-constraint generation (CCG)
optimizer.
It introduces `Robust::Description` and `Bilevel::Description`, writes
a runnable program on a small robust facility-location instance, and
shows how to read the result. The next page,
\ref lib_robust_ccg_separation, covers the bilevel separation models
in detail.

\section lib_robust_ccg_basics_problem A Two-Stage Robust MILP

A two-stage robust MILP takes the form

\f[
\min_{x\in X}\;\max_{u\in U}\;\min_{y\in Y(x,u)}\; f(x, y, u),
\f]

where \f$x\f$ collects the first-stage decisions (chosen now, so that
\f$X\f$ is mixed-integer), \f$u\f$ the uncertain parameters (ranging
over a polyhedral or mixed-integer set \f$U\f$), and \f$y\f$ the
recourse decisions (chosen after \f$u\f$ is revealed, so that
\f$Y(x, u)\f$ is LP or MILP). idol supports the case in which the data
of \f$Y(x, u)\f$ and of \f$f\f$ are *affine* in \f$u\f$.

**Running example — robust facility location.** Let \f$i = 1, \dots, F\f$
index facilities and \f$j = 1, \dots, C\f$ customers. With fixed opening
cost \f$f_i\f$, capacity \f$k_i\f$, demand \f$d_j\f$, and transportation
cost \f$t_{ij}\f$, let \f$x_i \in \{0, 1\}\f$ be the open/close decision
and \f$y_{ij} \in [0, 1]\f$ the fraction of customer \f$j\f$ served by
facility \f$i\f$. Nature may disrupt up to \f$\Gamma\f$ assignment edges
by setting \f$u_{ij} = 1\f$, which forbids that assignment:

\f[
U = \big\{\, u \in \{0, 1\}^{F \times C}\;:\;\textstyle\sum_{ij} u_{ij} \le \Gamma \,\big\}.
\f]

The problem reads

\f[
\min_{x \in \{0, 1\}^F}\;\sum_i f_i\, x_i \;+\;
\max_{u \in U}\;\min_{y \in Y(x, u)}\;\sum_{ij} t_{ij}\, d_j\, y_{ij},
\f]

with

\f[
Y(x, u) = \big\{\, y : \textstyle\sum_j d_j y_{ij} \le k_i,\;
                     \sum_i y_{ij} \ge 1,\;
                     y_{ij} \le x_i,\;
                     y_{ij} \le 1 - u_{ij},\;
                     y_{ij} \in [0, 1] \,\big\}.
\f]

The row \f$y_{ij} \le 1 - u_{ij}\f$ carries the affine dependence on
\f$u\f$ and is the only row that needs the uncertainty hooks of
`Robust::Description`.

\section lib_robust_ccg_basics_program The idol Program

The following program builds the deterministic model, tags its recourse
with `Bilevel::Description`, attaches the uncertainty through
`Robust::Description`, and solves by CCG.

```cpp
#include <iostream>
#include "idol/modeling.h"
#include "idol/mixed-integer/problems/facility-location-problem/FLP_Instance.h"
#include "idol/bilevel/modeling/Description.h"
#include "idol/robust/modeling/Description.h"
#include "idol/robust/optimizers/column-and-constraint-generation/ColumnAndConstraintGeneration.h"
#include "idol/robust/optimizers/column-and-constraint-generation/separation/FeasibilitySeparation.h"
#include "idol/robust/optimizers/column-and-constraint-generation/separation/OptimalitySeparation.h"
#include "idol/bilevel/optimizers/wrappers/MibS/MibS.h"
#include "idol/mixed-integer/optimizers/wrappers/Gurobi/Gurobi.h"

using namespace idol;

int main() {
    Env env;

    const auto      instance = Problems::FLP::read_instance_1991_Cornuejols_et_al("flp.data.txt");
    const unsigned  nF       = instance.n_facilities();
    const unsigned  nC       = instance.n_customers();
    const double    Gamma    = 2;

    Model model(env);
    const auto x = model.add_vars(Dim<1>(nF),    0., 1., Binary,     0., "x");
    const auto y = model.add_vars(Dim<2>(nF, nC), 0., 1., Continuous, 0., "y");

    std::list<Ctr> second_stage;
    for (unsigned i = 0; i < nF; ++i) {
        second_stage.push_back(model.add_ctr(
            idol_Sum(j, Range(nC), instance.demand(j) * y[i][j]) <= instance.capacity(i)));
    }
    for (unsigned j = 0; j < nC; ++j) {
        second_stage.push_back(model.add_ctr(idol_Sum(i, Range(nF), y[i][j]) >= 1));
    }
    for (unsigned i = 0; i < nF; ++i) {
        for (unsigned j = 0; j < nC; ++j) {
            second_stage.push_back(model.add_ctr(y[i][j] <= x[i]));
        }
    }

    model.set_obj_expr(idol_Sum(i, Range(nF),
          instance.fixed_cost(i) * x[i]
        + idol_Sum(j, Range(nC), instance.per_unit_transportation_cost(i, j)
                                 * instance.demand(j) * y[i][j])));

    Bilevel::Description bilevel(env);
    for (const auto& v : flatten<Var, 2>(y)) { bilevel.make_lower_level(v); }
    for (const auto& c : second_stage)       { bilevel.make_lower_level(c); }

    Model uncertainty_set(env);
    const auto u = uncertainty_set.add_vars(Dim<2>(nF, nC), 0., 1., Binary, 0., "u");
    uncertainty_set.add_ctr(
        idol_Sum(i, Range(nF), idol_Sum(j, Range(nC), u[i][j])) <= Gamma);

    Robust::Description robust(uncertainty_set);
    for (unsigned i = 0; i < nF; ++i) {
        for (unsigned j = 0; j < nC; ++j) {
            const auto c = model.add_ctr(y[i][j] <= 1);
            robust.set_uncertain_rhs(c, -u[i][j]);   // y_ij <= 1 - u_ij
            bilevel.make_lower_level(c);
        }
    }

    const auto mibs = Bilevel::MibS().with_feasibility_checker(Gurobi()).with_logs(false);

    model.use(
        Robust::ColumnAndConstraintGeneration(robust, bilevel)
            .with_master_optimizer(Gurobi())
            .with_initial_scenario_by_maximization(Gurobi())
            .with_initial_scenario_by_minimization(Gurobi())
            .add_separation(Robust::CCG::FeasibilitySeparation().with_bilevel_optimizer(mibs))
            .add_separation(Robust::CCG::OptimalitySeparation().with_bilevel_optimizer(mibs))
            .with_logs(true));
    model.optimize();

    std::cout << "Status:    " << model.get_status()   << '\n'
              << "Objective: " << model.get_best_obj() << '\n'
              << "Bound:     " << model.get_best_bound() << '\n';
    return 0;
}
```

The program prints the certified robust-optimal first-stage cost when
the status is `Optimal`. The remaining paragraphs walk through the
four modeling steps.

\subsection lib_robust_ccg_basics_recourse Describing the recourse

The second stage is identified through `Bilevel::Description`: every
recourse variable and every recourse constraint is tagged with
`make_lower_level(...)`. Everything that is not tagged stays in the
first stage.

```cpp
Bilevel::Description bilevel(env);
for (const auto& v : flatten<Var, 2>(y)) { bilevel.make_lower_level(v); }
for (const auto& c : second_stage)       { bilevel.make_lower_level(c); }
```

The `Bilevel::Description` is shared with the bilevel separation
solvers, which need to know who the follower is.

\subsection lib_robust_ccg_basics_uncertainty Describing the uncertainty

The uncertainty set is a plain `Model` built in the same environment
— here, binary variables \f$u_{ij}\f$ and a budget constraint
\f$\sum u_{ij} \le \Gamma\f$. `Robust::Description` wraps that model
and exposes three hooks that attach the affine dependence of the
deterministic model's data on \f$u\f$:

| Hook | Models the affine dependence in |
|---|---|
| `set_uncertain_rhs(ctr, aff(u))`            | constraint right-hand side |
| `set_uncertain_mat_coeff(ctr, var, aff(u))` | matrix coefficient on `var` in `ctr` |
| `set_uncertain_obj(var, aff(u))`            | objective coefficient on `var` |

In the facility-location example only the right-hand side is
uncertain, and only on the rows \f$y_{ij} \le 1\f$:

```cpp
const auto c = model.add_ctr(y[i][j] <= 1);
robust.set_uncertain_rhs(c, -u[i][j]);   // y_ij <= 1 - u_ij
```

The row is still added to the deterministic model (that is the
*nominal* data); the hook records the affine piece that CCG applies
whenever a new scenario materialises a recourse copy.

\subsection lib_robust_ccg_basics_algorithm How CCG solves it

CCG (Zeng and Zhao, 2013) replaces \f$U\f$ by a finite scenario set
\f$\tilde U \subseteq U\f$ and alternates a master and a separation
problem.

**Master.** With \f$\tilde U = \{u^{(1)}, \dots, u^{(K)}\}\f$, solve

\f[
\min_{x \in X,\; \eta,\; y^{(1)}, \dots, y^{(K)}}\;\eta
\qquad\text{s.t.}\qquad
\eta \ge f(x, y^{(k)}, u^{(k)}),\;\; y^{(k)} \in Y(x, u^{(k)})\;\;\forall k.
\f]

Its optimum \f$(x^\star, \eta^\star)\f$ gives a lower bound on the
robust problem.

**Separation.** Given \f$x^\star\f$, solve

\f[
\max_{u \in U}\;\min_{y \in Y(x^\star, u)}\; f(x^\star, y, u).
\f]

If the value does not exceed \f$\eta^\star\f$ (within tolerance),
\f$x^\star\f$ is robust-optimal. Otherwise the violating \f$u^\star\f$
is added to \f$\tilde U\f$ together with a fresh recourse copy, and
the process iterates — hence *columns and constraints*. The bilevel
models built by each separator are detailed in
\ref lib_robust_ccg_separation.

\subsection lib_robust_ccg_basics_optimizer Attaching the optimizer

`Robust::ColumnAndConstraintGeneration` is the CCG factory. It takes
the two descriptions and is configured through fluent setters:

- `with_master_optimizer(...)` solves the restricted master MILP.
- `with_initial_scenario_by_{min,max}imization(...)` pre-populates
  \f$\tilde U\f$ by optimizing the nominal objective over \f$U\f$;
  optional but usually cheaper than cold-starting.
- `add_separation(...)` registers a separator. Two separators are
  needed in general: `FeasibilitySeparation` detects \f$u\f$ such
  that \f$Y(x^\star, u) = \emptyset\f$, and `OptimalitySeparation`
  detects \f$u\f$ worsening the recourse cost. Each separator is
  configured with its own bilevel backend through
  `with_bilevel_optimizer(...)`.

```cpp
model.use(
    Robust::ColumnAndConstraintGeneration(robust, bilevel)
        .with_master_optimizer(Gurobi())
        .with_initial_scenario_by_maximization(Gurobi())
        .with_initial_scenario_by_minimization(Gurobi())
        .add_separation(Robust::CCG::FeasibilitySeparation().with_bilevel_optimizer(mibs))
        .add_separation(Robust::CCG::OptimalitySeparation().with_bilevel_optimizer(mibs)));
```

\subsection lib_robust_ccg_basics_result Reading the result

```cpp
std::cout << "Status:    " << model.get_status()     << '\n';
std::cout << "Objective: " << model.get_best_obj()   << '\n';   // worst-case cost at reported x
std::cout << "Bound:     " << model.get_best_bound() << '\n';   // master LB on the robust value
for (unsigned i = 0; i < nF; ++i) {
    std::cout << "x[" << i << "] = " << model.get_var_primal(x[i]) << '\n';
}
```

`get_var_primal(x[i])` returns the first-stage decision. The recourse
variables \f$y\f$ do not carry a single value — the master materializes
one copy per scenario in \f$\tilde U\f$.

`Optimal / Proved` is reported if and only if every registered
separator reports no violation. A heuristic separator alone therefore
does not certify robustness: pair it with an exact separator.

\section lib_robust_ccg_basics_next Next Steps

- \subpage lib_robust_ccg_separation — the three separators shipped
  with idol (`OptimalitySeparation`, `FeasibilitySeparation`,
  `UnifiedSeparation`), their bilevel backends, and the slack and
  dual bounds they require.
- \subpage lib_robust_ccg_master — solving the master problem inexactly, with
  valid lower bounds.
- \subpage lib_robust_ccg_scenarios — Benders cuts instead of copies of the
  second stage: constraint generation and semi-infinite constraint generation.
