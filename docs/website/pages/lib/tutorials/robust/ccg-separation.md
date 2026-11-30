\page lib_robust_ccg_separation Column-and-Constraint Generation: Separation
\brief Explains the separation problem of CCG, the bilevel reformulations `idol` builds, the choice of bilevel backend, and the two numerical knobs that most often matter — slack-variable bounds and dual-variable bounds.

\tableofcontents

This tutorial is the second of two on column-and-constraint generation (CCG).
The first one — [CCG: Basics](\ref lib_robust_ccg_basics) — introduces the
two-stage robust MILP, the CCG master loop, and a first working
configuration. We now zoom in on the **separation problem**: what `idol`
actually solves at each iteration to produce a new scenario, how to pick a
bilevel backend for it, and the two numerical knobs that most often matter
in practice.

\section lib_robust_ccg_separation_problem The Separation Problem

Recall the two-stage robust MILP from the first tutorial:

\f[
\min_{x\in X}\;\; f(x) \;+\; \max_{\xi\in\Xi}\;\min_{y\in Y(x,\xi)}\; d^\top y.
\f]

In CCG, the master solves a restricted problem on a finite scenario set
\f$\tilde\Xi\f$ and returns a candidate first-stage \f$x^*\f$. The
**separation problem** then asks whether \f$x^*\f$ stays optimal — or even
feasible — against *every* \f$\xi\in\Xi\f$. Fixing \f$x^*\f$ in the inner
min-max gives

\f[
\max_{\xi\in\Xi}\;\min_{y\in Y(x^*,\xi)}\; d^\top y,
\f]

which is a **bilevel program**: the leader controls \f$\xi\f$, the
follower controls \f$y\f$. The leader's objective is the follower's optimal
value; the follower is a linear(-ish) recourse program parametrised by
\f$\xi\f$.

`idol` ships three ready-made separators. Each one builds a different
bilevel model from the user-supplied `Robust::Description` and
`Bilevel::Description`, and hands it off to a bilevel optimizer. We state
each explicitly.

\subsection lib_robust_ccg_separation_problem_optimality OptimalitySeparation

The optimality separator targets \f$\xi\f$ that make the recourse cost
strictly worse than the master thinks. It builds the bilevel program

\f[
\begin{aligned}
    (\text{leader})\quad & \max_{\xi\in\Xi}\;\; \eta^\top y^\dagger \\
    \text{s.t.}\quad     & y^\dagger\in\arg\min_{y\in Y(x^*,\xi)}\; d^\top y,
\end{aligned}
\f]

where \f$\eta^\top y^\dagger\f$ reproduces the recourse part of the
original objective evaluated at the follower's optimum. In the code, this
is the default model produced by
`Separation::build_separation_problem()`: the upper level is
`result_description.make_upper_level` on every uncertainty variable /
uncertainty-set constraint; the lower level is
`result_description.make_lower_level` on every second-stage variable /
second-stage constraint; the recourse objective is set as
`result_description.set_lower_level_obj(...)`.

If the returned violation is strictly positive, the leader's \f$\xi^*\f$ is
added as a new scenario; otherwise, `OptimalitySeparation` certifies that
every \f$\xi\in\Xi\f$ gives a recourse cost at most as bad as the current
master objective — which, combined with a finite \f$\tilde\Xi\f$ that is
already **feasible** for every \f$\xi\in\Xi\f$, proves robust optimality
for the reported \f$x^*\f$.

The feasibility condition is the catch: `OptimalitySeparation` by itself
does not detect scenarios under which the recourse is *infeasible* — the
inner \f$\min_{y\in Y(x^*,\xi)}\f$ is simply \f$+\infty\f$ there and the
bilevel solver returns garbage. That is what `FeasibilitySeparation` is
for.

\subsection lib_robust_ccg_separation_problem_feasibility FeasibilitySeparation

The feasibility separator targets \f$\xi\f$ that make the recourse set
\f$Y(x^*,\xi)\f$ empty. For every lower-level constraint row
\f$a^\top y\;\lessgtr\;b\f$, `FeasibilitySeparation` introduces a
non-negative slack \f$s\ge 0\f$ and rewrites the row with the slack added
on the violated side; equalities get one slack per direction. The bilevel
model `idol` hands off is

\f[
\begin{aligned}
    (\text{leader})\quad & \max_{\xi\in\Xi}\;\; \sum_k s_k^\dagger \\
    \text{s.t.}\quad     & (s^\dagger, y^\dagger)\in\arg\min_{s\ge 0,\, y}\;\; -\sum_k s_k
                                                   \quad\text{over the slack-augmented recourse constraints}.
\end{aligned}
\f]

The follower *minimises the negative total slack*, i.e. it maximises
feasibility; a violation at the master solution is detected as a strictly
positive follower objective at the leader optimum. The slack definition
follows from the row's sense:
`GreaterOrEqual` ⇒ `add_slack(ctr, +1)`,
`LessOrEqual`    ⇒ `add_slack(ctr, -1)`,
`Equal`          ⇒ both.

Concretely, the separation call is

```cpp
#include "idol/robust/optimizers/column-and-constraint-generation/separation/FeasibilitySeparation.h"

ccg.add_separation(Robust::CCG::FeasibilitySeparation()
                       .with_bilevel_optimizer(bilevel_solver));
```

where `bilevel_solver` is one of the backends described in
\ref lib_robust_ccg_separation_backend below. Two secondary knobs are
available on this separator:

- `with_integer_slack_variables(bool)` — force the slacks to be integer.
  Useful if your recourse rows have integer right-hand sides and you want
  the separation to only report "whole-unit" infeasibilities. Off by
  default.
- `with_bounds_on_slack_variables(bool)` — place an *a priori* upper bound
  on each slack. See \ref lib_robust_ccg_separation_slack_bounds below.

\subsection lib_robust_ccg_separation_problem_bigmfree BigMFreeSeparation — joint feasibility + optimality, Ayoub–Poss style

`BigMFreeSeparation` is the joint separator: it rolls feasibility and
optimality into a *single* bilevel model, and is built to be solved
without any big-M coefficients. It is `idol`'s implementation of the
big-M-free decomposition of **Ayoub and Poss (2016)** for two-stage robust
linear optimization.

The idea is the same slack trick as for feasibility, but the follower's
objective is now the recourse cost **penalised** by a large coefficient on
the slacks. Writing \f$M>0\f$ for that coefficient, the bilevel model is

\f[
\begin{aligned}
    (\text{leader})\quad & \max_{\xi\in\Xi}\;\; d^\top y^\dagger\; -\; d^\top y^\star(x^*) \\
    \text{s.t.}\quad     & (y^\dagger, s^\dagger)\in\arg\min_{y,\,s\ge 0}\;\; d^\top y - M\sum_k s_k
                                                        \quad\text{over the slack-augmented recourse.}
\end{aligned}
\f]

The large positive coefficient `-M` on each slack in the follower
objective (see `__slack__…` names, obj coefficient `-m_M` in the source)
means that a feasible recourse always drives the slacks to zero: when
\f$Y(x^*,\xi)\neq\emptyset\f$ the follower returns the regular recourse
optimum and the leader observes the regular optimality signal; when
\f$Y(x^*,\xi)=\emptyset\f$ the follower absorbs the infeasibility into
slacks whose weight overwhelms \f$d^\top y\f$, and the leader observes a
large positive value. One call therefore separates on *both* criteria.

The slacks are attached both to second-stage **constraints** and to
second-stage **variable bounds** (one slack for the LB side, one for the
UB side when finite). That extra bound-side slack is why
`BigMFreeSeparation` requires every second-stage variable to carry finite
bounds — infinite bounds throw.

The usage is as simple as the other two separators:

```cpp
#include "idol/robust/optimizers/column-and-constraint-generation/separation/BigMFreeSeparation.h"

ccg.add_separation(Robust::CCG::BigMFreeSeparation()
                       .with_single_level_optimizer(Gurobi()));
```

Unlike `FeasibilitySeparation` / `OptimalitySeparation`, this separator
does **not** take a bilevel optimizer from the user: the bilevel model it
builds is reformulated internally (see
\ref lib_robust_ccg_separation_backend_bigmfree) into a single-level MILP
that the user-provided `with_single_level_optimizer` solves.

The `with_binary_uncertainty_set(bool)` knob switches the internal
reformulation; see the next section.

\section lib_robust_ccg_separation_backend Choosing a Bilevel Backend for Separation

The three separators split in two categories.

\subsection lib_robust_ccg_separation_backend_external FeasibilitySeparation and OptimalitySeparation — external bilevel solver

Both accept `with_bilevel_optimizer(OptimizerFactory)`. The factory is any
bilevel optimizer that implements `Bilevel::OptimizerInterface`; `idol`
ships three of them.

| Backend | Assumes about the recourse | Notes |
|---|---|---|
| `Bilevel::StrongDuality` | LP recourse (continuous follower, linear) | Replaces the inner \f$\min_y d^\top y\f$ with primal feasibility + dual feasibility + primal-dual equality; handed off to a plain single-level MILP optimizer via `with_single_level_optimizer`. Does *not* need bounds on dual variables when used on the primal / dual directly. |
| `Bilevel::KKT`           | LP recourse                              | KKT reformulation; complementarity can be linearised either with SOS1 (big-M-free) or with big-M. Supports bounds on dual variables through a `Reformulators::KKT::BoundProvider` — see \ref lib_robust_ccg_separation_dual_bounds. |
| `Bilevel::MibS`          | Integer recourse allowed                 | Delegates to the external MibS solver; requires the high-point relaxation to be *bounded*, which is what the slack-UB machinery of \ref lib_robust_ccg_separation_slack_bounds is for. |

Typical setup, with MibS as the exact backend and both separators enabled:

```cpp
#include "idol/bilevel/optimizers/wrappers/MibS/MibS.h"

const auto mibs = Bilevel::MibS().with_feasibility_checker(Gurobi()).with_logs(false);

ccg
    .add_separation(Robust::CCG::FeasibilitySeparation().with_bilevel_optimizer(mibs))
    .add_separation(Robust::CCG::OptimalitySeparation().with_bilevel_optimizer(mibs));
```

If the recourse is an LP, either `Bilevel::StrongDuality` or
`Bilevel::KKT` is a lighter alternative to MibS and does not require the
slack-UB machinery.

\subsection lib_robust_ccg_separation_backend_bigmfree BigMFreeSeparation — internal single-level reformulation

`BigMFreeSeparation` does its own bilevel-to-single-level rewriting; the
user plugs only a single-level MILP optimizer. Two paths exist, selected
by `with_binary_uncertainty_set(bool)`:

- **Default** (`with_binary_uncertainty_set(false)`) — internally uses
  `Bilevel::KKT` with **Kleinart cuts** (`with_kleinart_cuts(true)`). The
  Kleinart cuts linearise the follower's complementarity conditions
  without big-M; they do require finite bounds on the follower's dual
  variables, which `BigMFreeSeparation` supplies automatically via its
  built-in `BigMFreeSeparation::BoundProvider` (see
  \ref lib_robust_ccg_separation_dual_bounds).
- **Binary uncertainty** (`with_binary_uncertainty_set(true)`) — when
  \f$\Xi\subseteq\{0,1\}^n\f$ the max-min can be collapsed by dualizing
  the inner LP and lifting the product \f$\xi\, y\f$ exactly (binary on
  continuous) without any big-M. `idol` then uses
  `Bilevel::MinMax::Dualize` under the hood.

In both cases, you pick which MILP optimizer actually runs:

```cpp
ccg.add_separation(Robust::CCG::BigMFreeSeparation()
                       .with_single_level_optimizer(Gurobi())
                       .with_binary_uncertainty_set(true));   // only if Ξ is binary
```

Because `BigMFreeSeparation` already covers both criteria, it is
sufficient on its own and *replaces* the `Feasibility + Optimality` pair.

\subsection lib_robust_ccg_separation_backend_heuristic Heuristic separators and the certificate caveat

Any of the above backends can be replaced by a heuristic — for instance,
a PADM-based inner solve plugged into `Bilevel::StrongDuality`:

```cpp
#include "idol/mixed-integer/optimizers/padm/PADM.h"
#include "idol/bilevel/optimizers/StrongDuality/StrongDuality.h"

Annotation<double> initial_penalties(env, "initial_penalties", 1e1);
Annotation<unsigned int> adm_blocks(env, "sub_problem", 0);
// (... mark Ξ variables as sub-problem 1 ...)

const auto padm = Bilevel::StrongDuality()
    .with_single_level_optimizer(
        PADM(adm_blocks, initial_penalties)
            .with_default_sub_problem_spec(ADM::SubProblem().with_optimizer(Gurobi()))
            .with_penalty_update(PenaltyUpdates::Multiplicative(2))
            .with_rescaling_threshold(1e4)
            .with_logs(false));

ccg.add_separation(Robust::CCG::FeasibilitySeparation().with_bilevel_optimizer(padm))
   .add_separation(Robust::CCG::OptimalitySeparation().with_bilevel_optimizer(padm));
```

**Important:** a heuristic separator can *find* violating scenarios, but
its failure to find one does not certify that none exists, so plugging
only a heuristic breaks the CCG termination guarantee. In practice,
combine a heuristic with an exact separator by calling `add_separation`
twice — CCG runs them in registration order and declares robust optimality
only when *every* separator reports no violation.

\section lib_robust_ccg_separation_slack_bounds Bounds on Slack Variables

For `FeasibilitySeparation`, the slacks introduced on each recourse
constraint row are by default **upper-bounded** by a quantity derived from
the follower's variable bounds. Controlled via:

```cpp
Robust::CCG::FeasibilitySeparation()
    .with_bounds_on_slack_variables(true);   // default
```

For each row \f$a^\top y \;\lessgtr\; b\f$, writing
\f$\underline y_j,\;\overline y_j\f$ for the follower variable bounds,

\f[
L \;=\; \sum_j \min(a_j\underline y_j,\; a_j\overline y_j),\qquad
U \;=\; \sum_j \max(a_j\underline y_j,\; a_j\overline y_j),
\f]

and `idol` sets

\f[
\overline s \;=\;
\begin{cases}
    \max\!\big\{0,\; b - L\big\} & \text{slack on a `GreaterOrEqual` side,} \\
    \max\!\big\{0,\; U - b\big\} & \text{slack on a `LessOrEqual` side.}
\end{cases}
\f]

**Why this is on by default.** `Bilevel::MibS` requires the high-point
relaxation of the bilevel to be *bounded*. An unbounded slack variable in
the follower is enough to make the high-point relaxation unbounded, so
without `with_bounds_on_slack_variables(true)` the MibS backend will not
work on `FeasibilitySeparation`. The derived \f$\overline s\f$ above is
the tightest row-wise bound that is guaranteed to be valid without
further solver runs.

**Caveats.** The bound derivation throws if any follower variable has an
infinite bound — you must declare finite bounds on every second-stage
variable before enabling it. The resulting slack UB is correct but can be
loose; on tight recourse systems it may slow the bilevel backend more
than help.

**When to turn it off.** Set `with_bounds_on_slack_variables(false)` when
the chosen bilevel backend does not need a bounded high-point relaxation
— typically `Bilevel::StrongDuality` or `Bilevel::KKT` with SOS1. The
flag has no effect on `OptimalitySeparation` (no slacks) and is
unrelated to the slack bounds that `BigMFreeSeparation` manages
internally: those are tied to the big-M coefficient \f$M\f$ that
`BigMFreeSeparation` sets automatically from the master solution.

\section lib_robust_ccg_separation_dual_bounds Bounds on Dual Variables

Both `Bilevel::KKT` and `Bilevel::MinMax::Dualize` can embed a bilevel
subproblem in a single-level MILP only once the dual variables of the
follower (and, for KKT, their complementarities) have a concrete feasible
region. That region is described by a `Reformulators::KKT::BoundProvider`:

```cpp
class idol::Reformulators::KKT::BoundProvider {
public:
    virtual double get_ctr_dual_lb(const Ctr& t_ctr) = 0;
    virtual double get_ctr_dual_ub(const Ctr& t_ctr) = 0;
    virtual double get_ctr_slack_lb(const Ctr& t_ctr) = 0;
    virtual double get_ctr_slack_ub(const Ctr& t_ctr) = 0;
    virtual double get_var_lb_dual_ub(const Var& t_var) = 0;
    virtual double get_var_ub_dual_lb(const Var& t_var) = 0;
    virtual double get_var_lb(const Var& t_var);   // default: from the stored model
    virtual double get_var_ub(const Var& t_var);   // default: from the stored model
    virtual BoundProvider* clone() const = 0;
};
```

Each method returns a scalar bound on a specific dual/slack quantity of
the follower (the constraint duals, their complementarity slacks, the
duals attached to variable lower / upper bounds). A concrete
`BoundProviderMap` implementation ships in `idol` and lets you fill the
bounds by name, directly or from a file:

```cpp
#include "idol/mixed-integer/modeling/models/KKT.h"

Reformulators::KKT::BoundProviderMap bounds;
bounds.set_ctr_dual_lb(my_recourse_ctr, -1e3);
bounds.set_ctr_dual_ub(my_recourse_ctr,  1e3);
// ... or ...
auto loaded = Reformulators::KKT::BoundProviderMap::from_file("bounds.txt");
```

\subsection lib_robust_ccg_separation_dual_bounds_external Wiring bounds into Feasibility / Optimality separators

For `FeasibilitySeparation` and `OptimalitySeparation`, the bound provider
is attached to the **bilevel backend** passed to `with_bilevel_optimizer`
— the separator itself has no API for it. For `Bilevel::KKT`:

```cpp
auto kkt = Bilevel::KKT()
    .with_bound_provider(bounds)
    .with_single_level_optimizer(Gurobi());

ccg.add_separation(Robust::CCG::FeasibilitySeparation().with_bilevel_optimizer(kkt))
   .add_separation(Robust::CCG::OptimalitySeparation().with_bilevel_optimizer(kkt));
```

For `Bilevel::MinMax::Dualize` the hook is identical:

```cpp
auto dualize = Bilevel::MinMax::Dualize()
    .with_bound_provider(bounds)
    .with_single_level_optimizer(Gurobi());

ccg.add_separation(Robust::CCG::FeasibilitySeparation().with_bilevel_optimizer(dualize))
   .add_separation(Robust::CCG::OptimalitySeparation().with_bilevel_optimizer(dualize));
```

`Bilevel::StrongDuality` and `Bilevel::MibS` do not consume a bound
provider: the former relies on explicit primal-dual-equality (no big-M,
no complementarity to linearise), the latter delegates everything to
MibS.

\subsection lib_robust_ccg_separation_dual_bounds_bigmfree Dual bounds for BigMFreeSeparation

`BigMFreeSeparation` ships its own bound provider,
`BigMFreeSeparation::BoundProvider`, which derives dual bounds
automatically from the deterministic model's variable bounds and from the
big-M coefficient \f$M\f$ it maintains. You usually do not need to touch
it — the default already produces finite, consistent bounds.

If the auto-derived bounds are too loose (and the resulting single-level
MILP is slow), subclass `BigMFreeSeparation::BoundProvider` and override
the specific getters:

```cpp
class MyBounds : public Robust::CCG::BigMFreeSeparation::BoundProvider {
public:
    using BoundProvider::BoundProvider;
    double get_ctr_dual_ub(const Ctr& t_ctr) override { return /* problem-specific value */; }
    // override others as needed
    BoundProvider* clone() const override { return new MyBounds(*this); }
};
```

There is currently no public hook to inject a custom
`BigMFreeSeparation::BoundProvider` — the separator instantiates its own —
so this is a matter for direct source-level customisation if you need it.

---

That covers what `idol` actually solves in the separation step, how the
bilevel-to-single-level translation is performed, and the two numerical
knobs that have the largest impact on separation runtime. Return to
[CCG: Basics](\ref lib_robust_ccg_basics) for the overall master loop and
for the running facility-location example.
