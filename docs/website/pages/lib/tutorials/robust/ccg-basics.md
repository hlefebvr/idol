\page lib_robust_ccg_basics CCG (1/2): Robust Facility Location, End to End
\brief Model a two-stage robust MILP and solve it with column-and-constraint generation.

\tableofcontents

\section lib_robust_ccg_basics_two_stage Two-Stage Robust Problem

A two-stage robust MILP is a problem of the form

\f[
\min_{x\in X}\;\max_{u\in U}\;\min_{y\in Y(x,u)}\; f(x,y,u),
\f]

where \f$x\f$ collects the first-stage decisions (`X` mixed-integer),
\f$u\f$ the uncertain parameters (`U` the uncertainty set, polyhedral,
possibly mixed-integer), and \f$y\f$ the recourse decisions
(\f$Y(x,u)\f$ the recourse set, LP or MILP). `idol` supports the case
in which the data of \f$Y(x,u)\f$ and of \f$f\f$ are affine in \f$u\f$;
`Robust::Description` exposes three hooks to attach the uncertain pieces
to the deterministic model:

| Hook | Models the affine dependence in |
|---|---|
| `set_uncertain_rhs(ctr, aff(u))` | constraint right-hand side |
| `set_uncertain_mat_coeff(ctr, var, aff(u))` | matrix coefficient on `var` in `ctr` |
| `set_uncertain_obj(var, aff(u))` | objective coefficient on `var` |

\section lib_robust_ccg_basics_algorithm CCG Algorithm

CCG (Zeng and Zhao, 2013) replaces \f$U\f$ by a finite scenario set
\f$\tilde U \subseteq U\f$ and alternates a master and a separation
problem.

**Master.** With \f$\tilde U = \{u^{(1)},\dots,u^{(K)}\}\f$, solve

\f[
\min_{x\in X,\;\eta,\;y^{(1)},\dots,y^{(K)}}\;\eta
\qquad\text{s.t.}\qquad
\eta \ge f(x, y^{(k)}, u^{(k)}),\;\; y^{(k)}\in Y(x, u^{(k)})\;\;\forall k.
\f]

Its optimum \f$(x^*,\eta^*)\f$ gives a lower bound on the robust problem.

**Separation.** Given \f$x^*\f$, solve the adversarial problem

\f[
\max_{u\in U}\;\min_{y\in Y(x^*,u)}\; f(x^*, y, u).
\f]

If its value does not exceed \f$\eta^*\f$ (within tolerance),
\f$x^*\f$ is robust-optimal. Otherwise we add the violating \f$u^*\f$ to
\f$\tilde U\f$ together with a fresh recourse vector \f$y^{(K+1)}\f$ and
iterate — hence *columns and constraints*. `idol` ships three separators
whose bilevel models are detailed in
[CCG (2/2): Solving the Adversarial Problem](\ref lib_robust_ccg_separation).

\section lib_robust_ccg_basics_modeling Modeling in idol

A two-stage robust problem is expressed with three objects:

- a `Model` containing every variable and constraint;
- a `Bilevel::Description` tagging second-stage variables and constraints;
- a `Robust::Description` holding the uncertainty-set `Model` and the
  three uncertain-hook calls above.

**Running example.** Let \f$i=1,\dots,F\f$ index facilities and
\f$j=1,\dots,C\f$ customers. With demands \f$d_j\f$, capacities
\f$k_i\f$, fixed costs \f$f_i\f$ and transportation costs \f$t_{ij}\f$,
let \f$x_i\in\{0,1\}\f$ be the open/close decision and \f$y_{ij}\in[0,1]\f$
the fraction of customer \f$j\f$ served by facility \f$i\f$. Nature may
disrupt up to \f$\Gamma\f$ assignment edges by setting \f$u_{ij}=1\f$,
which forbids that assignment:

\f[
U = \big\{\, u\in\{0,1\}^{F\times C}\;:\;\textstyle\sum_{ij} u_{ij} \le \Gamma \,\big\}.
\f]

The robust facility-location problem is

\f[
\min_{x\in\{0,1\}^F}\;\sum_i f_i\, x_i \;+\;
\max_{u\in U}\;\min_{y\in Y(x,u)}\;\sum_{ij} t_{ij}\, d_j\, y_{ij},
\f]

with
\f$Y(x,u) = \{\, y : \sum_j d_j y_{ij}\le k_i,\; \sum_i y_{ij}\ge 1,\;
y_{ij}\le x_i,\; y_{ij}\le 1 - u_{ij},\; y_{ij}\in[0,1] \,\}\f$.
The row \f$y_{ij}\le 1 - u_{ij}\f$ carries the uncertainty: in idol it is
attached by `set_uncertain_rhs(c, -u[i][j])` on the nominal row
\f$y_{ij}\le 1\f$. The code building the full model:

```cpp
#include "idol/modeling.h"
#include "idol/mixed-integer/problems/facility-location-problem/FLP_Instance.h"
#include "idol/robust/modeling/Description.h"
#include "idol/bilevel/modeling/Description.h"

using namespace idol;

Env env;
const auto instance = Problems::FLP::read_instance_1991_Cornuejols_et_al("flp.data.txt");
const unsigned int nF = instance.n_facilities(), nC = instance.n_customers();

Model model(env);
const auto x = model.add_vars(Dim<1>(nF),   0., 1., Binary,     0., "x");
const auto y = model.add_vars(Dim<2>(nF,nC), 0., 1., Continuous, 0., "y");
std::list<Ctr> second_stage_ctrs;

for (unsigned int i = 0; i < nF; ++i)
    second_stage_ctrs.push_back(model.add_ctr(
        idol_Sum(j, Range(nC), instance.demand(j) * y[i][j]) <= instance.capacity(i)));
for (unsigned int j = 0; j < nC; ++j)
    second_stage_ctrs.push_back(model.add_ctr(
        idol_Sum(i, Range(nF), y[i][j]) >= 1));
for (unsigned int i = 0; i < nF; ++i)
    for (unsigned int j = 0; j < nC; ++j)
        second_stage_ctrs.push_back(model.add_ctr(y[i][j] <= x[i]));

model.set_obj_expr(idol_Sum(i, Range(nF),
      instance.fixed_cost(i) * x[i]
    + idol_Sum(j, Range(nC), instance.per_unit_transportation_cost(i,j) * instance.demand(j) * y[i][j])));

Bilevel::Description bilevel_description(env);
for (const auto& v : flatten<Var,2>(y)) bilevel_description.make_lower_level(v);
for (const auto& c : second_stage_ctrs) bilevel_description.make_lower_level(c);

Model uncertainty_set(env);
const double Gamma = 2;
const auto u = uncertainty_set.add_vars(Dim<2>(nF,nC), 0., 1., Binary, 0., "u");
uncertainty_set.add_ctr(idol_Sum(i, Range(nF), idol_Sum(j, Range(nC), u[i][j])) <= Gamma);

Robust::Description robust_description(uncertainty_set);
for (unsigned int i = 0; i < nF; ++i)
    for (unsigned int j = 0; j < nC; ++j) {
        const auto c = model.add_ctr(y[i][j] <= 1);
        robust_description.set_uncertain_rhs(c, -u[i][j]);   // y_ij <= 1 - u_ij
        bilevel_description.make_lower_level(c);
    }
```

\section lib_robust_ccg_basics_run Solving

```cpp
#include "idol/robust/optimizers/column-and-constraint-generation/ColumnAndConstraintGeneration.h"
#include "idol/robust/optimizers/column-and-constraint-generation/separation/FeasibilitySeparation.h"
#include "idol/robust/optimizers/column-and-constraint-generation/separation/OptimalitySeparation.h"
#include "idol/bilevel/optimizers/wrappers/MibS/MibS.h"
#include "idol/mixed-integer/optimizers/wrappers/Gurobi/Gurobi.h"

const auto mibs = Bilevel::MibS().with_feasibility_checker(Gurobi()).with_logs(false);

model.use(Robust::ColumnAndConstraintGeneration(robust_description, bilevel_description)
    .with_master_optimizer(Gurobi())
    .with_initial_scenario_by_maximization(Gurobi())
    .with_initial_scenario_by_minimization(Gurobi())
    .add_separation(Robust::CCG::FeasibilitySeparation().with_bilevel_optimizer(mibs))
    .add_separation(Robust::CCG::OptimalitySeparation().with_bilevel_optimizer(mibs))
    .with_logs(true));

model.optimize();
```

Two separators are needed in general: `FeasibilitySeparation` detects
\f$u\f$ such that \f$Y(x^*,u) = \emptyset\f$, `OptimalitySeparation`
detects \f$u\f$ worsening the recourse cost.
`with_initial_scenario_by_{min,max}imization` pre-populates \f$\tilde U\f$
by optimising the nominal objective over `U` with the provided
optimizer.

\section lib_robust_ccg_basics_reading Results

```cpp
std::cout << model.get_status()      << '\n';   // Optimal = certified robust-optimal
std::cout << model.get_best_obj()    << '\n';   // worst-case cost at reported x
std::cout << model.get_best_bound()  << '\n';   // master LB on the robust value
for (unsigned int i = 0; i < nF; ++i)
    std::cout << model.get_var_primal(x[i]) << '\n';
```

`get_var_primal(x[i])` returns the first-stage decision. The recourse
variables do not carry a single value — the master materialises one copy
per scenario in \f$\tilde U\f$. `Optimal / Proved` is reported if and only
if every separator reports no violation, so a heuristic separator alone
invalidates this guarantee; pair it with an exact separator.

Continue with [CCG (2/2): Solving the Adversarial Problem](\ref lib_robust_ccg_separation).
