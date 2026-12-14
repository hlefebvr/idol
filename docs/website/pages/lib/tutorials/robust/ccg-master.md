\page lib_robust_ccg_master CCG (3/3): Solving the Master Problem Inexactly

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

Let \f$U^j\f$ be the value of the master solution and \f$U\f$ the upper bound. After each master solve, the floor is set
to \f$U^j\f$ (aggressive floor, the default), which keeps the master optimizer from proving bounds below the value
it has already reached, or to the current lower bound. After each separation, the strategy chooses between two steps.

- **Exploration.** If a violated scenario is found and \f$U - U^j \ge \tilde\varepsilon\, |U|\f$, the scenario is
  added and the next master problem is solved with the same accuracy.
- **Exploitation.** If \f$U - U^j < \tilde\varepsilon\, |U|\f$, or if no violated scenario is found, the floor is reset
  to the current lower bound, the relative gap is multiplied by \f$\alpha\f$ and the time limit is increased by
  \f$\beta\f$. When no violated scenario is found, the master problem is solved again with the same scenarios.

The relative gap never goes below the relative gap tolerance of the master optimizer. If no violated scenario is found
while the master problem was already solved as accurately as possible with a valid floor, the run stops without proof,
as with the standard strategy.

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

- The exploration tolerance must be below \f$\varepsilon / (1 + \varepsilon)\f$, where \f$\varepsilon\f$ is the
  relative gap tolerance of column-and-constraint generation (Theorem 4 of the paper). By default, it is
  \f$0.75\, \varepsilon / (1 + \varepsilon)\f$.
- With a time limit, a master problem stopped by this limit with a solution is used like a solve to the relative gap;
  without a solution, it is solved again with the increased limit. Other limits, e.g., the time limit of the run,
  end the run.
- The relative gap and the time limit of the strategy never exceed the tolerances and limit set on the master optimizer
  itself.

After a run, the strategy reports the number of exploitations and of master solves with a valid lower bound:

```cpp
const auto& ccg = model.optimizer().as<Optimizers::Robust::ColumnAndConstraintGeneration>();
const auto& strategy = ccg.get_master_strategy().as<Robust::CCG::InexactMaster>();
std::cout << strategy.get_n_exploitations() << " exploitations" << std::endl;
```

\section lib_robust_ccg_master_differences Differences with the published method

- The paper assumes a positive objective and uses the relative gap \f$(U - U^j)/U\f$; idol uses \f$|U|\f$, so that the
  objective may have any sign, and starts without floor instead of \f$L = 0\f$.
- A violated scenario found when the strategy exploits is added to the master problem, while the paper discards it.
  The set of scenarios still only grows, and the convergence argument is unchanged.
- The relative gap is a single value, reduced at each exploitation, instead of a sequence indexed by iterations.
- The solution returned is the certified incumbent, i.e., the first-stage decision whose worst case defines the upper
  bound, rather than the last master solution.

\section lib_robust_ccg_master_next Next Steps

- \ref lib_robust_ccg_basics — the full CCG program and the two description objects.
- \ref lib_robust_ccg_separation — the separators and their bilevel backends.
