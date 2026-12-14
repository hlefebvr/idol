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

The example solves the problem twice.

- **At every adversarial problem.** Every optimality problem is solved to proved optimality, including the check of
  the penalty. Every upper bound found by CCG is therefore proved.
- **At the end.** Checking the penalty is the most expensive part of the method. The correction recommends checking
  it only once, at the end of CCG. With `with_lazy_certification(true)`, each separation stops at the first scenario
  that shows that \f$\hat x\f$ is worse than predicted, adds it to the master problem, and reports no upper bound. The
  penalty is checked only when no such scenario exists, which normally happens once, at the last iteration. As a
  consequence, CCG has no proved upper bound before its last iteration.

The master problem is solved by Gurobi with `with_infeasible_or_unbounded_info(true)`. Without it, Gurobi may report
that the master problem is infeasible or unbounded, without telling which, once every first-stage decision has been
excluded, and robust infeasibility cannot be proved.

\section example_robust_ccg_sub_output Output

The example prints

```
Penalty verified at every adversarial problem
  status: Optimal (Proved), objective: 11, bound: 11, iterations: 3, scenarios: 3
  back-ups: x_0=1 x_1=0 x_2=1
Penalty verified at the end (lazy certification)
  status: Optimal (Proved), objective: 11, bound: 11, iterations: 3, scenarios: 3
  back-ups: x_0=1 x_1=0 x_2=1
```

On this small instance, the feasibility problem already finds the scenarios that determine the optimum, so both runs
perform the same iterations.

\section example_robust_ccg_sub_code Code

\include ../examples/robust/ccg-sub.example.cpp
