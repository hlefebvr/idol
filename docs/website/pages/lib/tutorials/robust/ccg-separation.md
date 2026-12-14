\page lib_robust_ccg_separation CCG (2/3): Solving the Adversarial Problem
\brief The three CCG separators shipped with idol, their bilevel backends, and the slack and dual bounds they require.

\tableofcontents

The purpose of this page is to choose a separator for the adversarial
problem inside \ref lib_robust_ccg_basics, configure its bilevel
backend, and set the slack and dual bounds the backend needs.

The three separators (`OptimalitySeparation`, `FeasibilitySeparation`,
`UnifiedSeparation`) differ in which kind of violation they detect
and in how they express the adversarial problem as a bilevel. The
bilevel backend (`Bilevel::KKT`, `Bilevel::StrongDuality`,
`Bilevel::MibS`) determines how the bilevel is reformulated and solved;
some backends require bounds on the follower's slacks or duals.

\section lib_robust_ccg_separation_problem The adversarial problem

Let \f$x^\star\f$ be the current master solution and \f$\eta^\star\f$
its recorded value. The recourse set supported by `Robust::Description`
is

\f[
Y(x, u) \;=\; \{\, y \in \bar Y \;:\; W y \ge h(u) - T x \,\},
\f]

with \f$h(u)\f$ affine in \f$u\f$. Writing
\f$\tilde h(u) := h(u) - T x^\star\f$, the adversarial problem

\f[
\max_{u \in U}\;\min_{y \in Y(x^\star, u)}\; f(x^\star, y, u)
\f]

is a bilevel program — the leader picks \f$u \in U\f$, the follower
picks \f$y\f$ in the recourse set. Each separator rewrites it as a
bilevel model built from `Robust::Description` and `Bilevel::Description`.

\subsection lib_robust_ccg_separation_problem_optimality OptimalitySeparation

Detects \f$u\f$ worsening the recourse cost. Direct bilevel rewrite of
the adversarial problem:

\f[
\begin{aligned}
    \max_{u}\quad & f(x^\star, y^\dagger, u) \\
    \text{s.t.}\quad & u\in U, \\
                     & y^\dagger\in\arg\min_{y\in\bar Y}\big\{\; f(x^\star, y, u) \;:\; W y \ge \tilde h(u) \;\big\}.
\end{aligned}
\f]

It does not detect infeasibility of the recourse — when
\f$Y(x^\star,u) = \emptyset\f$ the inner \f$\min\f$ is \f$+\infty\f$ and the
bilevel solver returns an unusable certificate.

When `OptimalitySeparation` is used without `FeasibilitySeparation`, CCG assumes
**complete recourse**:
for every first-stage decision considered and every \f$u\in U\f$, a feasible
second-stage decision exists. This is a modeling assumption supplied by the
caller; CCG does not prove it. With incomplete recourse, add feasibility
separation before optimality separation. `UnifiedSeparation` is a separate
joint feasibility-and-optimality oracle.

A feasible but unfinished adversarial solve may supply a scenario. It does not
certify that no infeasible or worse scenario exists. If feasibility separation
stops without such a certificate, CCG does not use a subsequent optimality
separation to claim a robust upper bound.

```cpp
ccg.add_separation(Robust::CCG::OptimalitySeparation().with_bilevel_optimizer(backend));
```

\subsection lib_robust_ccg_separation_problem_feasibility FeasibilitySeparation

Detects \f$u\f$ such that \f$Y(x^\star,u) = \emptyset\f$. For each recourse
row we introduce a non-negative slack \f$s_k\ge 0\f$:

\f[
\begin{aligned}
    \max_{u}\quad & \textstyle\sum_{k=1}^m s_k^\dagger \\
    \text{s.t.}\quad & u\in U, \\
                     & (y^\dagger, s^\dagger)\in\arg\min_{y\in\bar Y,\,s\ge 0}\Big\{\; \textstyle\sum_k s_k \;:\;
                                 W y + s \ge \tilde h(u) \;\Big\}.
\end{aligned}
\f]

Equality rows get one slack per direction; `LessOrEqual` rows are first
brought back to \f$\ge\f$ form by flipping signs. A violation is a
strictly positive leader optimum.

```cpp
ccg.add_separation(Robust::CCG::FeasibilitySeparation().with_bilevel_optimizer(backend));
```

Options:
- `with_integer_slack_variables(bool)` — force integer slacks (off by default).
- `with_bounds_on_slack_variables(bool)` — upper-bound each slack
  (see \ref lib_robust_ccg_separation_slack_bounds).

\subsection lib_robust_ccg_separation_problem_unified UnifiedSeparation (Ayoub and Poss)

Joint feasibility and optimality in a single bilevel, with no big-M. On
top of the recourse-row slacks \f$s_k\f$, we attach one slack per finite
variable bound (\f$s_j^\mathrm{lb}, s_j^\mathrm{ub}\f$) and one on the
master value \f$\eta^\star\f$ (\f$s_0\f$). With \f$M>0\f$ large enough, the
bilevel model is

\f[
\begin{aligned}
    \max_{u}\quad    & M\sum_k s_k^\dagger
                     + M\sum_j \bigl(s_j^{\mathrm{lb},\dagger} + s_j^{\mathrm{ub},\dagger}\bigr)
                     + s_0^\dagger \\[2pt]
    \text{s.t.}\quad & u \in U, \\[2pt]
                     & \bigl(y^\dagger, s^\dagger, s^{\mathrm{lb},\dagger},
                             s^{\mathrm{ub},\dagger}, s_0^\dagger\bigr)
                       \in \arg\min_{y,\, s,\, s^{\mathrm{lb}},\, s^{\mathrm{ub}},\, s_0 \,\ge\, 0}
                       \left\{\;
                           M\!\sum_k s_k
                         + M\!\sum_j \bigl(s_j^{\mathrm{lb}} + s_j^{\mathrm{ub}}\bigr)
                         + s_0
                       \;:\;
                       \begin{array}{l}
                           W y + s \ge \tilde h(u), \\
                           y_j + s_j^{\mathrm{lb}}  \ge \underline{y}_j, \\
                           -y_j + s_j^{\mathrm{ub}} \ge -\overline{y}_j, \\
                           f(x^\star, y, u) - s_0  \le \eta^\star
                       \end{array}
                       \;\right\}.
\end{aligned}
\f]

When \f$Y(x^\star,u) \neq \emptyset\f$ the follower drives
\f$s, s^\mathrm{lb}, s^\mathrm{ub}\f$ to zero and the leader value
reduces to \f$s_0^\dagger = \max\{0,\, f(x^\star, y^\dagger, u) - \eta^\star\}\f$;
when \f$Y(x^\star,u) = \emptyset\f$ the leader value is of order \f$M\f$.
A single call thus separates on both criteria. Every second-stage
variable must carry finite bounds.

```cpp
ccg.add_separation(Robust::CCG::UnifiedSeparation()
    .with_single_level_optimizer(Gurobi()));          // no bilevel backend needed
```

\section lib_robust_ccg_separation_backend Bilevel Backend

For `FeasibilitySeparation` and `OptimalitySeparation`, the bilevel
factory is passed via `with_bilevel_optimizer(...)`:

| Backend | Recourse | Produces |
|---|---|---|
| `Bilevel::StrongDuality` | LP | primal feasibility \f$+\f$ dual feasibility \f$+\f$ primal-dual equality on \f$(y, \lambda)\f$; bilinear in \f$\tilde h(u)^\top\lambda\f$. |
| `Bilevel::KKT`           | LP | KKT system; complementarity linearised by SOS1 or by big-M; requires dual and slack bounds (see \ref lib_robust_ccg_separation_dual_bounds). |
| `Bilevel::MibS`          | integer allowed | hands off the bilevel to MibS; requires a bounded high-point relaxation (see \ref lib_robust_ccg_separation_slack_bounds). |
| `Bilevel::MinMax::AugmentedLagrangian` | integer allowed | binary uncertainty only; nested CCG on an exact augmented Lagrangian, no big-M (see \ref lib_bilevel_augmented_lagrangian). |

Both separators accept `with_lazy_certification(true)`: the bilevel backend may then stop at the first scenario that
violates the master, and is solved to proved optimality only when no such scenario exists (see the example
\ref example_robust_ccg_sub).

`UnifiedSeparation` performs its own bilevel-to-single-level
reformulation and takes a single-level MILP optimizer:

- **Default:** `Bilevel::KKT` with Kleinart cuts
  \f$\lambda_k \le M_k^\lambda(1 - z_k),\; W_k^\top y - \tilde h_k(u) \le M_k^g z_k,\; z_k\in\{0,1\}\f$,
  where \f$M_k^\lambda, M_k^g\f$ are finite constants derived from the
  dual and slack bounds — no big-M is introduced.
- **Binary uncertainty:** when \f$U\subseteq\{0,1\}^{n_u}\f$, setting
  `with_binary_uncertainty_set(true)` switches the reformulation to
  `Bilevel::MinMax::Dualize`, which dualises the follower LP and
  linearises \f$u \odot \lambda\f$ exactly (binary times continuous).

```cpp
Robust::CCG::UnifiedSeparation()
    .with_single_level_optimizer(Gurobi())
    .with_binary_uncertainty_set(true);               // if U is binary
```

A heuristic bilevel backend is allowed, but its failure to find a
violation does not certify robustness — pair it with an exact separator.

\section lib_robust_ccg_separation_slack_bounds Bounds on Slack Variables

Toggled on `FeasibilitySeparation`:

```cpp
Robust::CCG::FeasibilitySeparation()
    .with_bounds_on_slack_variables(true);            // default
```

For a row \f$a^\top y \ge b\f$ with \f$\underline y_j \le y_j \le \overline y_j\f$, set

\f[
L := \sum_j \min(a_j\underline y_j,\, a_j\overline y_j),\qquad
U_* := \sum_j \max(a_j\underline y_j,\, a_j\overline y_j),\qquad
\overline s := \max\{0,\, b - L\}.
\f]

For `LessOrEqual` rows, \f$\overline s := \max\{0,\, U_* - b\}\f$. This
bound is required by `Bilevel::MibS` (bounded high-point relaxation) and
throws if any follower variable has an infinite bound. Set the flag to
`false` when the backend does not need the bound, e.g.
`Bilevel::StrongDuality` or `Bilevel::KKT` with SOS1.

\section lib_robust_ccg_separation_dual_bounds Bounds on Dual Variables

Both `Bilevel::KKT` and `Bilevel::MinMax::Dualize` require finite bounds
on the follower duals. For the LP follower
\f$\min_y\{\, f(x^\star, y, u) \;:\; W y \ge \tilde h(u),\; \underline y \le y \le \overline y \,\}\f$,
denote \f$\lambda_k \ge 0\f$ the row dual, \f$\mu_j^-, \mu_j^+ \ge 0\f$ the
duals of \f$y_j \ge \underline y_j\f$ and \f$y_j \le \overline y_j\f$, and
\f$\sigma_k := W_k^\top y - \tilde h_k(u) \ge 0\f$ the row slack. KKT:

\f[
W^\top\lambda - \mu^- + \mu^+ = \nabla_y f,\qquad
\lambda_k \sigma_k = 0,\qquad
\mu_j^-(y_j - \underline y_j) = 0,\qquad
\mu_j^+(\overline y_j - y_j) = 0.
\f]

The bounds are supplied through a `Reformulators::KKT::BoundProvider`
(concrete subclass `BoundProviderMap`):

| Method | Bound on |
|---|---|
| `get_ctr_dual_ub(k)` | \f$\overline\lambda_k\f$ |
| `get_ctr_slack_ub(k)` | \f$\overline\sigma_k\f$ |
| `get_var_lb_dual_ub(j)` | \f$\overline{\mu_j^-}\f$ |
| `get_var_ub_dual_lb(j)` | \f$\overline{\mu_j^+}\f$ |
| `get_var_lb(j)`, `get_var_ub(j)` | \f$\underline y_j,\;\overline y_j\f$ |

Wired into the bilevel backend and inherited by
`FeasibilitySeparation` / `OptimalitySeparation`:

```cpp
Reformulators::KKT::BoundProviderMap bounds;
bounds.set_ctr_dual_ub(my_row,  1e3);
bounds.set_ctr_slack_ub(my_row, 1e3);
// ... or ...
auto bounds = Reformulators::KKT::BoundProviderMap::from_file("bounds.txt");

auto kkt = Bilevel::KKT().with_bound_provider(bounds).with_single_level_optimizer(Gurobi());

ccg.add_separation(Robust::CCG::FeasibilitySeparation().with_bilevel_optimizer(kkt))
   .add_separation(Robust::CCG::OptimalitySeparation().with_bilevel_optimizer(kkt));
```

`UnifiedSeparation` ships its own `UnifiedSeparation::BoundProvider`
auto-derived from the deterministic model. Subclass it when tighter
problem-specific bounds are available.

\section lib_robust_ccg_separation_next Next Steps

- \ref lib_robust_ccg_basics — the full CCG program and the two
  description objects.
