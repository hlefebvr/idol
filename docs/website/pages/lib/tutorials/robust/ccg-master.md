\page lib_robust_ccg_master CCG (3/4): Solving the Master Problem Inexactly

\tableofcontents

The master problem of column-and-constraint generation grows with every scenario, and solving it to optimality at
each iteration may dominate the solution time. This page presents the master strategies of
`Robust::ColumnAndConstraintGeneration`, which decide how the master problem is solved and which lower bound it
provides.

- `Robust::CCG::Standard` (default) solves the master problem with the tolerances of its optimizer.
- `Robust::CCG::InexactMaster` implements the inexact column-and-constraint generation of Tsang, Shehadeh and Curtis
  (2023), in which the master problem is solved to a relative gap, possibly within a time limit, which are tightened
  only when needed.

M. Y. Tsang, K. S. Shehadeh and F. E. Curtis (2023). An inexact column-and-constraint generation method to solve
two-stage robust optimization problems. *Operations Research Letters* 51(1), 92–98.

\section lib_robust_ccg_master_bounds Valid lower bounds from an inexact master problem

We write the robust problem as \f$v^\star = \min_{x \in X} c^\top x + \max_{u \in U} Q(x, u)\f$ and, for a finite set
\f$\tilde U \subseteq U\f$, the master problem with a floor \f$L\f$ as

\f[
\min_{x \in X,\; \eta}\; c^\top x + \eta
\qquad\text{s.t.}\qquad
\eta \ge Q(x, u) \;\; \forall u \in \tilde U, \qquad c^\top x + \eta \ge L.
\f]

Since the epigraph variable \f$\eta\f$ is unbounded above, the floor neither changes feasibility nor the optimal
first-stage decisions: the value of the master problem is \f$\max(m, L)\f$, where \f$m \le v^\star\f$ is its value
without floor. The bound \f$L^j\f$ returned by the master optimizer is therefore a valid lower bound on \f$v^\star\f$
in two cases.

- The floor is valid, i.e., \f$L\f$ is at most the current lower bound.
- The bound exceeds the floor, \f$L^j > L\f$: if \f$L > v^\star\f$, the master value would be exactly \f$L\f$, and no
  bound could exceed it (Proposition 5 of the paper).

idol requires \f$L^j\f$ to exceed \f$L\f$ by the absolute and relative gap tolerances of the master optimizer. Any
other bound is discarded, and the lower bound reported by column-and-constraint generation is the best valid bound
obtained so far. The upper bound is the certified one of the separations, so that the run terminates with `Optimal`
only if it holds for the robust problem.

\section lib_robust_ccg_master_algorithm Exploration and exploitation

Let \f$U^j\f$ be the value of the master solution and \f$U\f$ the certified upper bound. After each master solve, the
floor is set to \f$U^j\f$ (aggressive floor, the default), which keeps the master optimizer from proving bounds below
the value it has already reached, or to the current lower bound. After each separation, the strategy chooses between
two steps.

- **Exploration.** If a violated scenario is found and \f$U - U^j \ge \tilde\varepsilon\, |U|\f$, the scenario is
  added and the next master problem is solved with the same accuracy.
- **Exploitation.** If \f$U - U^j < \tilde\varepsilon\, |U|\f$, or if no violated scenario is found, the floor is reset
  to the current lower bound, the relative and absolute gaps are multiplied by \f$\alpha\f$ and the time limit is
  increased by \f$\beta\f$. When no violated scenario is found, the master problem is solved again with the same
  scenarios.

An exploitation is performed only if it changes the next master problem: an invalid floor, a gap above its target or
a master solve stopped by the time limit of the strategy. The gaps decrease down to the targets

\f[
\varepsilon_{\mathrm{MP}}^{\min} = \min\left(\varepsilon_{\mathrm{MP}}, \tfrac{\varepsilon}{2}\right),
\qquad
a_{\mathrm{MP}}^{\min} = \min\left(a_{\mathrm{MP}}, \tfrac{a}{2}\right),
\f]

where \f$\varepsilon\f$ and \f$a\f$ are the relative and absolute gap tolerances of column-and-constraint generation,
and \f$\varepsilon_{\mathrm{MP}}\f$ and \f$a_{\mathrm{MP}}\f$ those of the master optimizer, which are restored after each
solve. These targets suffice to terminate: if the master problem is solved with a valid floor, with
\f$U^j - L^j \le \max(\varepsilon_{\mathrm{MP}}^{\min} |U^j|, a_{\mathrm{MP}}^{\min})\f$, and no violated scenario is
found, then \f$U \le U^j + \delta\f$, where \f$\delta\f$ is the optimality tolerance of the separation, and the lower
bound is at least \f$L^j\f$, so that the gap of column-and-constraint generation is closed up to \f$\delta\f$. If it is
not, e.g., because the separation is inexact, the run stops without proof.

\section lib_robust_ccg_master_deferred Combination with deferred certification

With a separation that returns uncertified estimates (\ref example_robust_ccg_sub), the absence of a violated scenario
may only mean that the master problem is not accurate enough. Column-and-constraint generation then proceeds from the
cheapest to the most expensive step:

1. it terminates if the certified bounds close the gap;
2. it certifies the estimated incumbent if the estimated gap is closed;
3. it exploits if the master problem can be solved more accurately;
4. otherwise, it certifies the best estimate;
5. otherwise, it stops without proof.

Estimates and floors never enter the certified bounds: closing the estimated gap only triggers a certification, and a
floor is used as a lower bound only through the rule of \ref lib_robust_ccg_master_bounds.

\section lib_robust_ccg_master_api Configuration

```cpp
model.use(
    Robust::ColumnAndConstraintGeneration(robust, bilevel)
        .with_master_optimizer(Gurobi())
        .with_master_strategy(Robust::CCG::InexactMaster()
                .with_initial_relative_gap(.02)      // initial relative gap of the master problem
                .with_gap_reduction(.8)              // alpha
                .with_exploration_tolerance(5e-5)    // epsilon tilde
                .with_aggressive_floor(true)         // L = U^j after each master solve
                .with_time_limit(300, 600)           // initial time limit and increase beta
                .with_exploitation_frequency(10))    // exploit after 10 master solves without valid bound
        .add_separation(Robust::CCG::OptimalitySeparation().with_bilevel_optimizer(kkt)));
```

- The exploration tolerance must be below \f$\varepsilon / (1 + \varepsilon)\f$ (Theorem 4 of the paper). By default,
  it is \f$0.75\, \varepsilon / (1 + \varepsilon)\f$.
- The initial absolute gap is that of the master optimizer.
- With a time limit, a master problem stopped by this limit with a solution is used like a solve to the relative gap;
  without a solution, it is solved again with the increased limit. Other limits, e.g., the time limit of the master
  optimizer or of the run, end the run.

After a run, the strategy reports the number of exploitations and of master solves with a valid lower bound:

```cpp
const auto& ccg = model.optimizer().as<Optimizers::Robust::ColumnAndConstraintGeneration>();
const auto& strategy = ccg.get_master_strategy().as<Robust::CCG::InexactMaster>();
std::cout << strategy.get_n_exploitations() << " exploitations" << std::endl;
```

\section lib_robust_ccg_master_fidelity Relation to the published method

**Faithful.** The floor constraint, the validity rule for lower bounds (Proposition 1), the test between exploration
and exploitation, the reduction of the relative gap, the time-limit variant and the exploitation-frequency variant
follow Algorithms 2 to 4 of the paper.

**Extensions with a justification.**

- The paper assumes \f$c^\top x + Q(x, u) \ge K > 0\f$ and uses \f$(U - U^j)/U\f$. idol uses \f$|U|\f$ and starts
  without floor instead of \f$L = 0\f$; the validity rule does not depend on the sign, and termination is argued with
  the targets above rather than with Proposition 2, which uses positivity.
- The paper lets the relative gap tend to zero; idol stops at targets that suffice to terminate, and also controls the
  absolute gap, without which a master optimizer may stop early near a zero objective.
- A violated scenario found when the strategy exploits is added, while the paper discards it. Scenarios are never
  repeated, since a scenario of the master problem cannot be violated, so finitely many are added.
- The paper assumes relatively complete recourse. The floor does not change the feasibility of the master problem, so
  feasibility cuts and proofs of infeasibility remain valid.
- An exploitation that changes nothing is skipped, and the solution returned is the certified incumbent.

**Assumptions.** Finite termination requires a finite set of scenarios that can be added (e.g., a finite uncertainty
set, or a separation returning vertices of a polytope), a separation whose violation test is exact up to its
optimality tolerance, master solves that end in finite time, and exact arithmetic. With an inexact separation or with
deferred certification, the argument of the paper does not apply directly: the run terminates if each separation is
finite and certifications are finitely many, which holds for the Lagrangian method under the assumptions of
\ref example_robust_ccg_sub; otherwise, it stops without proof.

M. Y. Tsang, K. S. Shehadeh and F. E. Curtis (2023). An inexact column-and-constraint generation method to solve
two-stage robust optimization problems. *Operations Research Letters* 51(1), 92–98.

\section lib_robust_ccg_master_next Next Steps

- \ref lib_robust_ccg_basics — the full CCG program and the two description objects.
- \ref lib_robust_ccg_separation — the separators and their bilevel backends.
