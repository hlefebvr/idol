\page lib_robust_ccg_basics Column-and-Constraint Generation: Basics
\brief Introduces two-stage robust MILPs and shows how to solve them with the column-and-constraint generation (CCG) algorithm in `idol`.

\tableofcontents

This tutorial introduces the column-and-constraint generation (CCG)
algorithm of [Zeng and Zhao (2013)](https://doi.org/10.1016/j.orl.2013.05.003)
and shows how to model and solve a two-stage robust mixed-integer linear
program (MILP) with `idol`.
The tutorial is self-contained — it assumes familiarity with MILPs but no
prior exposure to robust optimization or to `idol`'s robust API.

\section lib_robust_ccg_basics_two_stage Two-Stage Robust Problems

A **two-stage robust MILP** has first-stage decisions \f$x\f$ chosen *before*
an uncertain parameter \f$\xi\in\Xi\f$ is revealed, and recourse decisions
\f$y(\xi)\f$ chosen *after* \f$\xi\f$ is known. Writing
\f$f(x) = c^\top x\f$ for the first-stage cost and \f$d^\top y\f$ for the
recourse cost, a standard form is

\f[
\min_{x\in X}\;\; f(x) \;+\; \max_{\xi\in\Xi}\;\min_{y\in Y(x,\xi)}\; d^\top y,
\f]

where \f$X\f$ is the first-stage feasible set (typically mixed-integer),
\f$\Xi\f$ is the uncertainty set, and
\f$Y(x,\xi) = \{\, y : T(\xi) x + W(\xi) y \ge h(\xi)\,\}\f$ is the recourse
feasible set, which may depend on both \f$x\f$ and \f$\xi\f$. The objective
is to pick \f$x\f$ so that the worst-case recourse cost is minimized.

Two features matter in what follows:

- **Only the first stage is "here-and-now".** The recourse decision is
  chosen once \f$\xi\f$ is known; nothing in the model forces a single
  \f$y\f$ to be good for every scenario.
- **The inner min-max is adversarial.** For every candidate \f$x\f$, nature
  picks the worst admissible \f$\xi\f$. This is what distinguishes robust
  from stochastic optimization (where \f$\xi\f$ is random with a known
  distribution) and from one-stage robust optimization (where \f$y\f$ must
  be chosen before \f$\xi\f$).

The model classes `idol` currently supports are of this form, with \f$\Xi\f$
given as a (possibly mixed-integer) polyhedral set.

\section lib_robust_ccg_basics_algorithm The CCG Algorithm

Enumerating the (uncountably many) values of \f$\xi\in\Xi\f$ is infeasible.
**Column-and-constraint generation** replaces the full uncertainty set by
a finite *scenario set* \f$\tilde\Xi \subseteq \Xi\f$ and iteratively
enriches it:

1. **Master problem** — solve the restricted problem
   \f[
     \min_{x\in X,\, y^{(k)}\in Y(x,\,\xi^{(k)})} \; f(x) + \eta,
     \quad\text{s.t.}\;\; \eta \ge d^\top y^{(k)}\;\; \forall \xi^{(k)}\in\tilde\Xi.
   \f]
   Because \f$\tilde\Xi\subseteq\Xi\f$, its optimal value is a *lower bound*
   on the true robust problem.
2. **Separation (adversarial) problem** — fix the master's \f$x^*\f$ and
   ask nature to pick a worst \f$\xi\f$:
   \f[
     \max_{\xi\in\Xi}\;\min_{y\in Y(x^*,\xi)}\; d^\top y.
   \f]
   If no violating \f$\xi\f$ is found, \f$x^*\f$ is robust-optimal.
   Otherwise, the violating \f$\xi^*\f$ is added to \f$\tilde\Xi\f$ together
   with a fresh copy of the recourse variables \f$y^{(k+1)}\f$ (hence
   *columns and constraints*), and we go back to step 1.

Each iteration strictly refines \f$\tilde\Xi\f$ by one scenario. Under mild
regularity assumptions (\f$\Xi\f$ compact, \f$Y(x,\xi)\f$ bounded, exact
separation), the algorithm terminates in a finite number of iterations
with an optimal \f$x\f$.

\section lib_robust_ccg_basics_modeling Modeling in idol

A two-stage robust problem is expressed in `idol` with three building blocks:

- a **deterministic model** that contains every variable and every
  constraint, with the uncertain parameters replaced by placeholder
  nominal values;
- a **`Bilevel::Description`** that marks which variables and constraints
  belong to the second stage (the *lower level* of the separation
  problem — see the \ref lib_robust_ccg_separation "second tutorial");
- a **`Robust::Description`** that holds the uncertainty set and the
  uncertain affine expressions attached to the deterministic model.

The following running example is a robust version of the fixed-charge
facility location problem (FLP): assign customers to facilities while
reserving robustness against adversarial disruptions
\f$\xi_{ij}\in\{0,1\}\f$ on at most \f$\Gamma\f$ assignment edges.

```cpp
#include "idol/modeling.h"
#include "idol/mixed-integer/problems/facility-location-problem/FLP_Instance.h"
#include "idol/robust/modeling/Description.h"
#include "idol/bilevel/modeling/Description.h"

using namespace idol;

Env env;

const auto instance = Problems::FLP::read_instance_1991_Cornuejols_et_al("flp.data.txt");
const unsigned int n_facilities = instance.n_facilities();
const unsigned int n_customers  = instance.n_customers();

/* --- deterministic model ---------------------------------------------- */

Model model(env);
const auto x = model.add_vars(Dim<1>(n_facilities), 0., 1., Binary,     0., "x");
const auto y = model.add_vars(Dim<2>(n_facilities, n_customers),
                              0., 1., Continuous,                       0., "y");
std::list<Ctr> second_stage_ctrs;

for (unsigned int i = 0; i < n_facilities; ++i) {
    second_stage_ctrs.push_back(model.add_ctr(
        idol_Sum(j, Range(n_customers), instance.demand(j) * y[i][j])
            <= instance.capacity(i)));
}
for (unsigned int j = 0; j < n_customers; ++j) {
    second_stage_ctrs.push_back(model.add_ctr(
        idol_Sum(i, Range(n_facilities), y[i][j]) >= 1));
}
for (unsigned int i = 0; i < n_facilities; ++i) {
    for (unsigned int j = 0; j < n_customers; ++j) {
        second_stage_ctrs.push_back(model.add_ctr(y[i][j] <= x[i]));
    }
}

model.set_obj_expr(idol_Sum(i, Range(n_facilities),
    instance.fixed_cost(i) * x[i]
    + idol_Sum(j, Range(n_customers),
          instance.per_unit_transportation_cost(i, j)
        * instance.demand(j) * y[i][j])));
```

The second stage is then declared by tagging the recourse variables and
the recourse constraints:

```cpp
/* --- second stage ----------------------------------------------------- */

Bilevel::Description bilevel_description(env);
for (const auto& y_ij : flatten<Var, 2>(y)) {
    bilevel_description.make_lower_level(y_ij);
}
for (const auto& c : second_stage_ctrs) {
    bilevel_description.make_lower_level(c);
}
```

The uncertainty set is a plain `Model` that defines \f$\Xi\f$. Here, we
allow at most \f$\Gamma = 2\f$ assignment disruptions:

```cpp
/* --- uncertainty set -------------------------------------------------- */

Model uncertainty_set(env);
const double Gamma = 2;
const auto xi = uncertainty_set.add_vars(Dim<2>(n_facilities, n_customers),
                                         0., 1., Binary, 0., "xi");
uncertainty_set.add_ctr(idol_Sum(i, Range(n_facilities),
                                 idol_Sum(j, Range(n_customers), xi[i][j]))
                        <= Gamma);
```

The last ingredient wires the uncertainty to the deterministic model.
`Robust::Description::set_uncertain_rhs` tells `idol` how the uncertain
parameter \f$\xi\f$ perturbs the right-hand side of a constraint:

```cpp
/* --- uncertainty-to-model coupling ------------------------------------ */

Robust::Description robust_description(uncertainty_set);

for (unsigned int i = 0; i < n_facilities; ++i) {
    for (unsigned int j = 0; j < n_customers; ++j) {
        const auto c = model.add_ctr(y[i][j] <= 1);
        robust_description.set_uncertain_rhs(c, -xi[i][j]);  // y_ij <= 1 - xi_ij
        bilevel_description.make_lower_level(c);
    }
}
```

The symmetric helpers `set_uncertain_mat_coeff` and `set_uncertain_obj` let
you place \f$\xi\f$ inside a matrix coefficient or inside the objective,
respectively; the `View` on `Robust::Description` gives read-only access to
the uncertain affine expressions attached to each constraint, variable, or
objective component.

\section lib_robust_ccg_basics_first_working A First Working CCG Implementation

`idol` ships CCG as an `OptimizerFactory`. The minimal working
configuration needs a master optimizer and at least one separation
strategy. On the example above:

```cpp
#include "idol/robust/optimizers/column-and-constraint-generation/ColumnAndConstraintGeneration.h"
#include "idol/robust/optimizers/column-and-constraint-generation/separation/FeasibilitySeparation.h"
#include "idol/robust/optimizers/column-and-constraint-generation/separation/OptimalitySeparation.h"
#include "idol/bilevel/optimizers/wrappers/MibS/MibS.h"
#include "idol/mixed-integer/optimizers/wrappers/Gurobi/Gurobi.h"

const auto mibs = Bilevel::MibS().with_feasibility_checker(Gurobi()).with_logs(false);

auto ccg = Robust::ColumnAndConstraintGeneration(robust_description, bilevel_description)
    .with_master_optimizer(Gurobi())
    .add_separation(Robust::CCG::FeasibilitySeparation().with_bilevel_optimizer(mibs))
    .add_separation(Robust::CCG::OptimalitySeparation().with_bilevel_optimizer(mibs))
    .with_logs(true);

model.use(ccg);
model.optimize();
```

Three things are worth pointing out:

- `add_separation` can be called as many times as you need: for this
  problem class both a **feasibility** separator (does there exist a
  \f$\xi\f$ for which the current \f$x^*\f$ makes the recourse
  infeasible?) and an **optimality** separator (does there exist a
  \f$\xi\f$ that strictly worsens the master's objective?) are required.
  The second tutorial discusses when each applies.
- Each separator takes a **bilevel optimizer**. The separation problem is
  a bilevel program (the inner \f$\min_y\f$ becomes a lower-level problem);
  `idol` lets you choose which bilevel solver to use for it.
- Good initial scenarios shorten the loop. `with_initial_scenario_by_minimization`
  and `with_initial_scenario_by_maximization` pre-populate \f$\tilde\Xi\f$
  by minimizing / maximizing the nominal objective over \f$\Xi\f$ with the
  provided MILP optimizer:
  ```cpp
  ccg.with_initial_scenario_by_maximization(Gurobi())
     .with_initial_scenario_by_minimization(Gurobi());
  ```

\section lib_robust_ccg_basics_reading_results Reading the Results

Once `model.optimize()` returns, the usual `Model` accessors work as for
any other optimizer:

```cpp
std::cout << "Status:    " << model.get_status()    << '\n';
std::cout << "Reason:    " << model.get_reason()    << '\n';
std::cout << "Objective: " << model.get_best_obj()  << '\n';
std::cout << "Bound:     " << model.get_best_bound() << '\n';

for (unsigned int i = 0; i < n_facilities; ++i) {
    std::cout << "x[" << i << "] = " << model.get_var_primal(x[i]) << '\n';
}
```

Interpretation:

- `get_var_primal(x[i])` returns the **first-stage** decision. The
  recourse variables \f$y\f$ do not have a single meaningful value — their
  value is scenario-dependent, and the master only materialises copies
  \f$y^{(k)}\f$ for each scenario in \f$\tilde\Xi\f$.
- `get_best_obj()` is the worst-case cost attained by the reported
  \f$x\f$ over the finite scenario set actually generated; when the status
  is `Optimal`, no violating \f$\xi\in\Xi\setminus\tilde\Xi\f$ exists, so
  this is also the true robust-optimal value.
- `get_best_bound()` is the master's objective — a valid lower bound on
  the true robust problem throughout the run.
- The status is `Optimal` / `Proved` only when the algorithm has
  terminated because the separation reported no violation. Any heuristic
  separator must therefore be composed with an exact one to preserve this
  guarantee — see the second tutorial.

Where to go next:

- [Column-and-constraint generation: Separation](\ref lib_robust_ccg_separation) —
  the exact mathematical form of the separation problem, how to pick a
  bilevel backend, and tuning knobs such as bounds on slack and dual
  variables.
