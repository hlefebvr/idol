\page lib_padm_bilevel Penalty Alternating Direction Method (Bilevel Problems)
\brief Solve a bilevel program by combining a strong-duality reformulation with PADM.

\tableofcontents

The purpose of this page is to solve a bilevel program by composing
`Bilevel::StrongDuality` with the penalty alternating direction method
(PADM) exposed as `idol::PADM`.
The strong-duality reformulation of a linear follower introduces a
bilinearity in the leader's right-hand side times the follower's
duals; PADM alternates between the two blocks and penalises the
dual-feasibility violation.

This page assumes familiarity with `Bilevel::Description`
(\ref lib_bilevel_linear_description) and with the PADM configuration
documented in \ref lib_padm_nonlinear.

\section lib_padm_bilevel_problem A First Bilevel Problem

Consider the parametric bilevel program

\f[
\begin{aligned}
\min_{x, y, \delta}\quad & \delta^2 \\
\text{s.t.}\quad & y = 1, \\
                 & (x, y) \in \arg\min_{x', y'}\;\bigl\{\, -2 x' - y' \;:\;
                     (1 + \delta)\, x' + y' \le 1,\; x', y' \ge 0 \,\bigr\}, \\
                 & \delta \in \mathbb{R}.
\end{aligned}
\f]

The leader picks \f$\delta\f$; the follower reacts by solving a small
LP whose right-hand-side data depends linearly on \f$\delta\f$. The
coupling constraint \f$y = 1\f$ forces the follower's response to
include \f$y = 1\f$.

\section lib_padm_bilevel_program The idol Program

```cpp
#include <iostream>
#include "idol/modeling.h"
#include "idol/bilevel/modeling/Description.h"
#include "idol/bilevel/optimizers/StrongDuality/StrongDuality.h"
#include "idol/mixed-integer/optimizers/padm/PADM.h"
#include "idol/mixed-integer/optimizers/padm/SubProblem.h"
#include "idol/mixed-integer/optimizers/padm/PenaltyUpdates.h"
#include "idol/mixed-integer/optimizers/wrappers/Gurobi/Gurobi.h"

using namespace idol;

int main() {
    Env env;
    Model model(env);

    const auto x     = model.add_var(0,    Inf, Continuous, 0, "x");
    const auto y     = model.add_var(0,    Inf, Continuous, 0, "y");
    const auto delta = model.add_var(-Inf, Inf, Continuous, 0, "delta");

    model.set_obj_expr(delta * delta);
    const auto c        = model.add_qctr((1 + delta) * x + y - 1, LessOrEqual);
    const auto coupling = model.add_ctr(y == 1);

    Bilevel::Description description(env);
    description.make_lower_level(x);
    description.make_lower_level(y);
    description.make_lower_level(c);
    description.set_lower_level_obj(-2 * x - y);

    Annotation<unsigned int> decomposition(env, "block", 0);
    delta.set(decomposition, 1);

    Annotation<double> initial_penalties(env, "initial_penalty", 1e2);

    const auto strong_duality = Bilevel::StrongDuality(description);
    const auto padm = PADM(decomposition, initial_penalties)
                        .with_default_sub_problem_spec(
                            ADM::SubProblem().with_optimizer(Gurobi()))
                        .with_penalty_update(PenaltyUpdates::Multiplicative(2))
                        .with_rescaling_threshold(1e4)
                        .with_logs(true);

    model.use(strong_duality + padm);
    model.optimize();

    std::cout << "Status:    " << model.get_status()     << '\n'
              << "Objective: " << model.get_best_obj()   << '\n'
              << "delta = "    << model.get_var_primal(delta) << '\n'
              << "x = "        << model.get_var_primal(x)     << '\n'
              << "y = "        << model.get_var_primal(y)     << '\n';
    return 0;
}
```

The remaining paragraphs walk through the composition
`strong_duality + padm` and its configuration.

\subsection lib_padm_bilevel_compose Composing the strong-duality reformulation with PADM

`Bilevel::StrongDuality(description)` turns the bilevel program into a
single-level program in \f$(x, y, \lambda)\f$ augmented with the
follower's dual-feasibility and primal-dual equality constraints. The
primal-dual equality is bilinear in \f$\delta\f$ and the follower's
duals, which prevents a direct MILP solve.

`operator+` attaches an inner single-level optimizer to the
reformulation. Passing `PADM(...)` as that inner optimizer tells idol
to solve the reformulation by PADM:

```cpp
model.use(strong_duality + padm);
```

Equivalent to `strong_duality.with_single_level_optimizer(padm)`.

\subsection lib_padm_bilevel_blocks Block decomposition

Block 0 contains everything except \f$\delta\f$: the original leader
and follower variables, and the follower's duals introduced by the
strong-duality reformulation. Block 1 contains \f$\delta\f$ alone.

```cpp
Annotation<unsigned int> decomposition(env, "block", 0);
delta.set(decomposition, 1);
```

With that split, the primal-dual equality becomes linear within each
block: fixing \f$\delta\f$ makes block 0 an LP; fixing block 0 makes
block 1 a one-variable QP.

\subsection lib_padm_bilevel_penalty Penalties

`Annotation<double> initial_penalties(env, "initial_penalty", 1e2)`
sets the initial penalty of every coupling constraint to \f$100\f$. The
primal-dual equality produced by `Bilevel::StrongDuality` is
automatically included among the coupling constraints and is
penalised; `PenaltyUpdates::Multiplicative(2)` doubles the penalty of
every violated coupling constraint after each sweep.

A per-constraint override is used when the application needs to keep
a specific coupling constraint exact. For instance, when the
dual-feasibility equation must be enforced by the inner solver rather
than penalised, its annotation can be set to a strictly negative
value.

\subsection lib_padm_bilevel_result Reading the result

Status, objective, and primal values are queried on the model exactly
as for any other optimizer; see \ref lib_milp_basics_status. PADM
reports `Optimal / NotSpecified` when every coupling constraint is
satisfied within tolerance; it does not certify global optimality of
the bilevel program.

\section lib_padm_bilevel_next Next Steps

- \ref lib_padm_nonlinear — PADM on a decomposable nonlinear program,
  with a full walk-through of the block annotation, the penalty
  annotation, and the penalty-update schemes.
- \ref lib_bilevel_linear — exact alternatives for linear bilevel
  programs (KKT, strong duality with a MIQP solver, min–max
  dualization).
