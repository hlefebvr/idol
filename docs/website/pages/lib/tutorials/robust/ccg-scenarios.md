\page lib_robust_ccg_scenarios CCG (4/4): Benders and Semi-Infinite Constraint Generation

\tableofcontents

Column-and-constraint generation adds, for every scenario found, a copy of the second-stage problem to the master
problem. With a linear second stage, a scenario may instead be represented by Benders cuts on its second-stage value.
This page presents the scenario strategies of `Robust::ColumnAndConstraintGeneration`, which make constraint generation
(Bertsimas et al., 2012) and semi-infinite constraint generation (Flambard, Arslan and Detienne, 2025) available
within the same optimizer as column-and-constraint generation (Zeng and Zhao, 2013).

- D. Bertsimas, E. Litvinov, X. A. Sun, J. Zhao and T. Zheng (2012). Adaptive robust optimization for the security
  constrained unit commitment problem. *IEEE Transactions on Power Systems* 28(1), 52–63.
- P. Flambard, A. N. Arslan and B. Detienne (2025). A semi-infinite constraint generation algorithm for two-stage
  robust optimization problems. *INFORMS Journal on Computing*, doi:10.1287/ijoc.2025.1491.

\section lib_robust_ccg_scenarios_cuts Benders cuts for a scenario

We consider a second-stage linear program \f$Q(x, u) = \min \{ q^\top y : W y \ge b(u) - T(u) x,\; l \le y \le \bar y \}\f$
for a first-stage decision \f$x\f$ and a scenario \f$u\f$. For a master solution \f$\hat x\f$, let \f$D\f$ be the dual
bound of \f$Q(\hat x, u)\f$ and \f$\pi\f$ the duals of its rows. By weak duality, for every \f$x\f$,

\f[
Q(x, u) \ge D + \pi^\top T(u) (\hat x - x),
\f]

so that \f$\theta \ge D + \pi^\top T(u) (\hat x - x)\f$ is a valid cut on the second-stage epigraph \f$\theta\f$, to which
the uncertain first-stage costs \f$c(u)^\top x\f$ are added. If \f$Q(\hat x, u)\f$ is infeasible, the same construction
applied to its phase-one problem, which minimizes the violation of the rows, gives a feasibility cut. Uncertain
constraints without second-stage variables are added to the master problem as such.

The cut is valid for any fixed scenario, including uncertain second-stage costs and coefficients. The lower bound of the
master problem remains valid whatever the cuts, and the upper bound is still given by the separations only.

\section lib_robust_ccg_scenarios_methods Three methods in one optimizer

The scenario strategy, given with `with_scenario_strategy`, decides how a scenario enters the master problem.

| Method | Scenario strategy | Separations |
|---|---|---|
| Column-and-constraint generation | `Robust::CCG::RecourseCopies` (default) | as in \ref lib_robust_ccg_separation |
| Constraint generation (Benders) | `Robust::CCG::BendersCuts` | as in \ref lib_robust_ccg_separation |
| Semi-infinite constraint generation | `Robust::CCG::BendersCuts` | `Robust::CCG::BendersSeparation`, then as above |

With `BendersCuts` alone, each scenario returned by a separation receives one cut, at the master solution of its
iteration. Semi-infinite constraint generation keeps these scenarios in a pool, and `BendersSeparation`, placed first,
refines their cuts: for each pooled scenario, the second-stage problem is solved at the master solution, and the cut is
added if it is violated. The master problem is solved again as long as a pooled scenario has a violated cut; the
separations that search for new scenarios, which solve harder bilevel problems, run only afterwards.

Iterations count outer iterations only, i.e., master solves followed by a search for new scenarios, and the iteration
limit applies to them; master solves followed only by `BendersSeparation` are inner iterations, counted by
`get_n_master_solves()`.

```cpp
model.use(
    Robust::ColumnAndConstraintGeneration(robust, bilevel)
        .with_master_optimizer(Gurobi())
        .with_scenario_strategy(Robust::CCG::BendersCuts())
        .add_separation(Robust::CCG::BendersSeparation()
                .with_cut_selection(true)
                .with_pool_expansion(true))
        .add_separation(Robust::CCG::OptimalitySeparation().with_bilevel_optimizer(kkt)));
```

\section lib_robust_ccg_scenarios_heuristics Cut selection, pool expansion and mountain climbing

Once a violated cut is found for a pooled scenario, its duals \f$\pi\f$ define the scenario

\f[
u' \in \arg\max_{u \in U} \; \pi^\top \left( b(u) - T(u) \hat x \right),
\f]

computed by a linear program over the uncertainty set.

- **Cut selection** (`with_cut_selection`): the cut given by the duals \f$\pi\f$ at \f$u'\f$, at least as deep at
  \f$\hat x\f$, replaces the cut of the pooled scenario. If the second-stage costs or coefficients depend on the
  uncertainty, \f$\pi\f$ need not be feasible at \f$u'\f$: the cut of \f$u'\f$ is then computed from its own
  second-stage problem and added if it is deeper.
- **Pool expansion** (`with_pool_expansion`): \f$u'\f$ is added to the pool, and separated at the next round.

A cut is added at most once per round.
- **Mountain climbing** (`with_mountain_climbing`): the two steps, a new scenario for fixed duals and new duals for a
  fixed scenario, are repeated as long as the value of the cut at \f$\hat x\f$ increases, and the last scenario is
  added to the pool. With `with_mountain_climbing_scenarios` and `with_mountain_climbing_cuts`, every intermediate
  scenario is added to the pool, and every intermediate cut to the master problem.

Mountain climbing is an alternating direction method with two blocks, the scenario and the duals of the second-stage
problem, and no coupling constraint. It is solved by `idol::PADM`, warm-started at the pooled scenario and the duals of
its cut; `with_mountain_climbing_configuration` gives access to this optimizer, e.g., to change its style or its logs.
Since the duals are fixed when the scenario changes, mountain climbing requires second-stage costs and coefficients that
do not depend on the uncertainty.

These heuristics only propose scenarios and cuts: every cut added is valid.

\section lib_robust_ccg_scenarios_bounded Bounding the master problem

With Benders cuts, the master problem may be unbounded as long as its epigraph has no cut. By default, the initial
scenarios (`add_initial_scenario`, `with_initial_scenario_by_maximization`, ...) are added as copies of the second-stage
problem, which bounds the master problem. With `with_initial_scenarios_as_copies(false)`, the master problem over the
initial scenarios is solved once instead: its bound \f$L\f$ gives the valid floor \f$c^\top x + \theta \ge L\f$, and the
initial scenarios enter the pool with a cut at its solution. Without initial scenario, the master problem is bounded as
soon as its first cut is added, provided the first-stage feasible set is bounded.

The scenario strategy is independent of the master strategy (\ref lib_robust_ccg_master), so that, e.g., semi-infinite
constraint generation may be combined with an inexact master problem.

\section lib_robust_ccg_scenarios_assumptions Assumptions and relation to the published method

`BendersCuts` requires continuous second-stage variables, a linear objective and an adjustable robust problem. Finite
termination of the outer loop requires the separations to return scenarios from a finite set, e.g., the vertices of a
polytope; the inner loop terminates since the duals of the second-stage problem take finitely many values at
vertices. Neither is enforced: the cuts and bounds are valid for any scenario of the uncertainty set.

Compared with the reference implementation of the paper:

- a cut is violated beyond the optimality (or feasibility) tolerance, rather than beyond ten times the absolute
  tolerance;
- the master problem is bounded by initial scenarios, kept as copies or through a valid floor, rather than by
  \f$\theta \ge 0\f$, which assumes nonnegative second-stage costs;
- feasibility cuts come from a phase-one problem rather than from a normalized dual;
- mountain climbing stops as soon as the value of the cut does not increase by more than the optimality tolerance.

\section lib_robust_ccg_scenarios_next Next Steps

- \ref lib_robust_ccg_basics — the full CCG program and the two description objects.
- \ref lib_robust_ccg_separation — the separators and their bilevel backends.
- \ref lib_robust_ccg_master — solving the master problem inexactly.
