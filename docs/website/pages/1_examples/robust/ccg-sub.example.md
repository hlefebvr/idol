\page example_robust_ccg_sub ccg-sub
\brief Solves a two-stage robust problem with binary uncertainty by column-and-constraint generation, with the
    adversarial problems solved by the Lagrangian method of Subramanyam and its penalty checked as in the correction
    of Lefebvre and Subramanyam.

\tableofcontents

This example solves a two-stage robust optimization problem by column-and-constraint generation, following
Subramanyam (2022) and the correction of Lefebvre and Subramanyam (2025). It is written for readers who know
mixed-integer linear programming but not necessarily robust or bilevel optimization.

- A. Subramanyam (2022). A Lagrangian dual method for two-stage robust optimization with binary uncertainties.
  *Optimization and Engineering* 23(4), 1831–1871.
- H. Lefebvre and A. Subramanyam (2025). Correction to: A Lagrangian dual method for two-stage robust optimization
  with binary uncertainties. arXiv:2411.04307.

\section example_robust_ccg_sub_problem The problem

A company places back-up equipment at three sites, at a cost of 4 per site. Later, some sites fail; at most two of
them fail at the same time, but which ones is not known in advance. Each failed site must then be covered, either by
its back-up or by the company's single emergency unit, at a cost of 3.

This is a *two-stage robust* problem. The back-ups are decided now, before the failures are known: they are the
*first-stage* decisions \f$x\f$. The failures are the *uncertainty* \f$u\f$, with \f$u_i = 1\f$ if site \f$i\f$ fails.
Once the failures are known, the use of the emergency unit is decided: it is the *second-stage* decision \f$y\f$. The
company wants the smallest cost in the worst case:

\f[
\min_{x \in \{0,1\}^3} \; 4 \sum_i x_i + \max_{u \in U} \; \min_{y \in \{0,1\}^3}
\left\{ 3 \sum_i y_i \;:\; x_i + y_i \ge u_i \text{ for all } i,\; \sum_i y_i \le 1 \right\},
\qquad
U = \left\{ u \in \{0,1\}^3 : \sum_i u_i \le 2 \right\}.
\f]

With a single back-up, the two other sites may fail together, and the emergency unit cannot cover both: the second
stage has no solution. Such a first-stage decision is *robust-infeasible*. With two back-ups, the worst case is the
failure of the third site, covered by the emergency unit. The optimal cost is \f$2 \times 4 + 3 = 11\f$.

\section example_robust_ccg_sub_ccg Column-and-constraint generation

The worst case is taken over all scenarios in \f$U\f$, which are too many to enumerate in realistic problems.
Column-and-constraint generation (CCG) only considers the scenarios that matter. It alternates between two steps.

- **Master problem.** The first stage is optimized against the scenarios found so far, with one copy of the second
  stage per scenario. Since only some scenarios are considered, its value is a lower bound on the optimal cost.
- **Adversarial problems.** For the first-stage decision \f$\hat x\f$ of the master problem, the worst scenario is
  searched for. If it reveals that \f$\hat x\f$ is worse than the master problem predicted, it is added to the master
  problem and the master problem is solved again. Otherwise, \f$\hat x\f$ is optimal.

There are two adversarial problems, handled by two separation objects.

- `Robust::CCG::FeasibilitySeparation` searches for a scenario in which the second stage has no solution. To do
  so, it adds a slack variable to every second-stage constraint and computes the scenario that maximizes the minimal
  total slack. A positive value means that \f$\hat x\f$ is robust-infeasible for this scenario.
- `Robust::CCG::OptimalitySeparation` searches for the scenario with the largest second-stage cost. It runs only
  once \f$\hat x\f$ has passed the feasibility check.

Each adversarial problem is a min–max problem between two players: the adversary chooses the scenario, and the
company then reacts with its best second-stage decision. Here the adversary's decisions are binary and the company's
reaction is a mixed-integer linear program.

\section example_robust_ccg_sub_method The adversarial problems

The adversarial problems are solved by `Bilevel::MinMax::AugmentedLagrangian`, presented in
\ref lib_bilevel_augmented_lagrangian. In short, the scenario \f$u\f$ is removed from the second-stage constraints by
giving the second stage a continuous copy \f$z\f$ of \f$u\f$ and charging a penalty \f$\rho\f$ for each unit of
difference between \f$z\f$ and \f$u\f$. The resulting problem is solved by an inner column-and-constraint generation.
Its value is the true worst case only if the penalty is large enough, in which case it is called *exact*.

- **Feasibility problem.** Every constraint of this problem has its own slack variable, with cost 1. From this
  structure, idol computes an exact penalty automatically, so no check of the penalty is needed and no additional
  optimizer is required.
- **Optimality problem.** No exact penalty is known. The optimizer doubles the penalty until the copy \f$z\f$ agrees
  with the scenario, then checks that the penalty is exact by solving one additional problem, in which the penalty
  becomes a variable. This problem contains SOS1 constraints and requires an optimizer that supports them, here
  Gurobi, given by `with_verification_optimizer`. Since the optimality problem is only solved for robust-feasible
  first-stage decisions, every scenario has a second-stage solution, and the check of the bilevel optimizer for
  scenarios without one is disabled with `with_follower_feasibility_check(false)`.

\section example_robust_ccg_sub_modes When the penalty is checked

Checking the penalty, i.e., solving the problem with SOS1 constraints, is the most expensive step of the method. The
example solves the problem with three strategies, which differ only in when this check is performed. The penalty
itself is always adjusted locally, by increasing it until the copy agrees with the scenario.

| Strategy | Configuration | The penalty is checked |
|---|---|---|
| Systematic | default | at every optimality separation |
| Lazy | `OptimalitySeparation::with_lazy_certification(true)` | when no violated scenario is found with the current penalty |
| Deferred | `AugmentedLagrangian::with_penalty_verification(false)` and `OptimalitySeparation::with_deferred_certification(true)` | for the best estimated incumbent, when the estimated gap closes |

\subsection example_robust_ccg_sub_bounds Certified and estimated upper bounds

Let \f$\hat v\f$ denote the objective value of the master solution \f$\hat x\f$, first-stage costs included, and
\f$W(\hat x)\f$ its true worst-case second-stage value. Three quantities must be distinguished.

- The exact value of an evaluated scenario: a lower bound on \f$W(\hat x)\f$, used to decide whether the scenario
  violates the master solution.
- The penalized optimum: an *estimate* of \f$W(\hat x)\f$, which may be too optimistic when the penalty is not exact.
- A certified bound, obtained from the check of the penalty: a valid upper bound on \f$W(\hat x)\f$.

CCG reports `Optimal` only when its *certified* upper bound meets its lower bound. Estimates are kept separately, in
the estimated upper bound and its estimated incumbent, and are never reported as certified bounds.

\subsection example_robust_ccg_sub_lazy Lazy certification

With lazy certification, `OptimalitySeparation` passes the cutoff \f$-(\hat v + \varepsilon)\f$ to its bilevel
optimizer, where \f$\varepsilon\f$ is the optimality tolerance. A scenario whose exact value exceeds the cutoff is
added without checking the penalty. Otherwise, the penalty is checked at \f$\hat x\f$: either the check certifies the
worst-case value of \f$\hat x\f$, or the penalty is increased and the search for a violated scenario resumes. This
variant never uses an estimated bound, and the check concerns the current master solution.

\subsection example_robust_ccg_sub_deferred Deferred certification

Deferred certification follows the correction of Lefebvre and Subramanyam (2025). The optimality separation returns
the exact value of a scenario and an estimate, without checking the penalty; the penalty is increased, as in their
Algorithm 2, as soon as the copy deviates from the scenario during the inner column-and-constraint generation. CCG
keeps the best estimate and its first-stage solution, the estimated incumbent, which need not be the current master
solution. When the estimated upper bound meets the lower bound, right after a master problem is solved or after a
separation, the estimated incumbent is certified by checking its penalty once. If the certified value is larger than
the estimate, it replaces the estimate, the penalty of the next separations is increased to the value recovered by
the check, and CCG continues with its existing master problem, scenarios and lower bound.

The check is problem T of the correction, built over the follower decisions enumerated when the estimate was computed,
for the first-stage decision of the estimated incumbent; the penalized problem is not solved again. When no violated
scenario is found while the estimated gap is open, CCG first tries to solve its master problem more accurately, if
its master strategy allows it (\ref lib_robust_ccg_master), and checks the penalty only otherwise.

\subsection example_robust_ccg_sub_convergence Finite convergence

Assume that the uncertainty set and the integer second-stage decisions are finite, and exact arithmetic.

1. Each separation is finite: the inner column-and-constraint generation enumerates finitely many integer
   second-stage decisions, and the penalty is doubled finitely many times, since any deviation of the copy is strictly
   worse once the penalty exceeds an exact one.
2. Each iteration that adds a scenario adds one that violates the master solution by more than \f$\varepsilon\f$. A
   scenario already in the master problem cannot be violated, so no scenario is added twice, and finitely many
   scenarios are added.
3. Lazy certification: a failed check sets the penalty to the optimal penalty of the checked problem, which is exact
   for the current set of integer second-stage decisions; another failure requires this set to grow.
4. Deferred certification: each certification either certifies the estimated incumbent or increases the penalty and
   replaces the estimate by a certified value. An estimate is certified at most once, and new estimates arise only
   from new separations, so finitely many certifications occur.

In both variants, CCG stops without claiming optimality if no violated scenario is found while the certified bounds do
not close the gap, e.g., because of the tolerances of a sub-problem.

\subsection example_robust_ccg_sub_fidelity Relation to the published method

- **Faithful.** The penalized problem, its solution by an inner column-and-constraint generation, the local increase of
  the penalty during the inner iterations (Algorithm 2 of the correction), problem T and its bound, and the deferred
  check of the estimated incumbent when the estimated gap closes (Section 5.2 of the correction).
- **Extensions with a justification.** The follower decisions \f$D\f$ are kept across separations, since any subset
  of follower decisions gives a valid problem T; T uses a single free penalty with SOS1 constraints, whose optimal
  value equals that of problem (15) of the correction; a scenario is added only if it violates the master solution,
  which preserves finiteness since no scenario is repeated; the penalty of the feasibility problem is deduced from its
  slack variables; and the lazy variant, with its convergence argument above.
- **Assumptions.** Binary uncertainty, discrete follower decisions with finite bounds, a follower problem bounded
  below, and exact arithmetic. Combined with an inexact master problem, the argument above holds as long as the
  master strategy performs finitely many exploitations per set of scenarios, which is the case for
  `Robust::CCG::InexactMaster`.

\subsection example_robust_ccg_sub_master Master problem

The master problem is solved by Gurobi with `with_infeasible_or_unbounded_info(true)`. Without it, Gurobi may report
that the master problem is infeasible or unbounded, without telling which, once every first-stage decision has been
excluded, and robust infeasibility cannot be proved.

\section example_robust_ccg_sub_output Output

The example prints

```
Systematic certification
  status: Optimal (Proved), objective: 11, bound: 11, iterations: 3, scenarios: 3, deferred certifications: 0
  back-ups: x_0=1 x_1=0 x_2=1
Lazy certification
  status: Optimal (Proved), objective: 11, bound: 11, iterations: 3, scenarios: 3, deferred certifications: 0
  back-ups: x_0=1 x_1=0 x_2=1
Deferred certification
  status: Optimal (Proved), objective: 11, bound: 11, iterations: 3, scenarios: 3, deferred certifications: 1
  back-ups: x_0=1 x_1=0 x_2=1
```

On this small instance, the feasibility problem already finds the scenarios that determine the optimum, so the three
runs perform the same iterations; the deferred run checks the penalty once.

\section example_robust_ccg_sub_code Code

\include ../examples/robust/ccg-sub.example.cpp
