\page lib_padm_nonlinear Penalty Alternating Direction Method (Nonlinear Problems)
\brief Decompose a nonlinear program into easier blocks and solve them in alternation with a penalty-driven feasibility correction.

\tableofcontents

The purpose of this page is to solve a nonlinear program with idol by
the penalty alternating direction method (PADM): the variables are
partitioned into blocks, the coupling constraints are penalised in the
objective, and the blocks are optimised in Gauss-Seidel or Jacobi
sweeps while the penalty parameters grow.
It introduces the `idol::PADM` factory, the block annotation, the
penalty annotation, the per-block `ADM::SubProblem` configuration, and
the available penalty-update schemes.

Bilevel-specific usage is covered in \ref lib_padm_bilevel.

\section lib_padm_nl_problem A First Decomposable Nonlinear Problem

Consider the small bilinear feasibility-plus-cost problem

\f[
\begin{aligned}
\min_{x, y, \delta}\quad & \delta^2 \\
\text{s.t.}\quad & (1 + \delta)\, x + y \le 1, \\
                 & y = 1, \\
                 & x, y \ge 0,\;\delta \in \mathbb{R}.
\end{aligned}
\f]

The bilinearity \f$\delta \cdot x\f$ links the two groups
\f$\{x, y\}\f$ and \f$\{\delta\}\f$. Fixing \f$\delta\f$ makes the
first group an LP; fixing \f$\{x, y\}\f$ makes \f$\delta\f$ a
one-variable QP. PADM alternates between the two groups, penalising
any violation of the bilinear constraint by a growing weight.

\section lib_padm_nl_program The idol Program

```cpp
#include <iostream>
#include "idol/modeling.h"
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
    model.add_qctr((1 + delta) * x + y - 1, LessOrEqual);
    model.add_ctr(y == 1);

    Annotation<unsigned int> decomposition(env, "block", 0);
    delta.set(decomposition, 1);

    Annotation<double> initial_penalties(env, "initial_penalty", 1e2);

    model.use(PADM(decomposition, initial_penalties)
                .with_default_sub_problem_spec(
                    ADM::SubProblem().with_optimizer(Gurobi()))
                .with_penalty_update(PenaltyUpdates::Multiplicative(2))
                .with_rescaling_threshold(1e4)
                .with_logs(true));
    model.optimize();

    std::cout << "Status:    " << model.get_status()     << '\n'
              << "Objective: " << model.get_best_obj()   << '\n'
              << "x = "        << model.get_var_primal(x)     << '\n'
              << "y = "        << model.get_var_primal(y)     << '\n'
              << "delta = "    << model.get_var_primal(delta) << '\n';
    return 0;
}
```

The remaining paragraphs walk through the decomposition annotation,
the penalty annotation, the subproblem specification, and the
penalty-update scheme.

\subsection lib_padm_nl_blocks Declaring the blocks

Blocks are declared with an `Annotation<unsigned int>` whose default
value is the identifier of the first block. Every variable whose
annotation is not explicitly overridden stays in the default block.

```cpp
Annotation<unsigned int> decomposition(env, "block", 0);
delta.set(decomposition, 1);          // move delta to block 1
// x and y are left at the default (block 0)
```

A constraint that involves variables from a single block is kept in
that block's subproblem; a constraint whose variables span more than
one block is a *coupling constraint* and is penalised.

\subsection lib_padm_nl_penalty Declaring the initial penalties

The initial penalty of each coupling constraint is carried by an
`Annotation<double>`. The default value is the initial penalty applied
to every coupling constraint; a per-constraint override replaces the
default:

```cpp
Annotation<double> initial_penalties(env, "initial_penalty", 1e2);
// my_ctr.set(initial_penalties, 5e3);   // optional per-constraint override
```

A coupling constraint whose penalty is set to a strictly negative
value is left out of the penalisation. This is the hook used by
\ref lib_padm_bilevel to protect a strong-duality equality from
penalisation and to pass it to the subproblem that handles it exactly.

\subsection lib_padm_nl_subproblem Per-block subproblem specification

Each block is solved as a standalone model by an optimizer specified
through an `ADM::SubProblem`. `with_default_sub_problem_spec(...)`
assigns one spec to every block, while `with_sub_problem_spec(id, ...)`
overrides a single block.

```cpp
PADM(decomposition, initial_penalties)
    .with_default_sub_problem_spec(ADM::SubProblem().with_optimizer(Gurobi()))
    .with_sub_problem_spec(1,
        ADM::SubProblem().with_optimizer(Gurobi())
                         .with_initial_point(my_starting_point));
```

`with_initial_point(point, force = false)` seeds the first solve of
the block; `force = true` overrides any point produced by an earlier
sweep.

\subsection lib_padm_nl_penalty_update Penalty-update scheme

After each sweep, the penalties of the coupling constraints that
remain violated are increased. `with_penalty_update(...)` selects the
scheme:

- `PenaltyUpdates::Additive(step)` — add a constant step to every
  violated penalty;
- `PenaltyUpdates::Multiplicative(factor)` — multiply every violated
  penalty by a constant factor (several factors can be passed to
  rotate through diversification rounds);
- `PenaltyUpdates::Adaptive({...})` — combine several schemes and let
  PADM decide which to use at each stabilisation plateau.

`with_rescaling_threshold(threshold)` normalises every penalty down to
one when the largest penalty exceeds the threshold, to avoid numerical
blow-up. `with_style(ADM::GaussSeidel)` (default) updates after each
block within a sweep; `ADM::Jacobi` uses a frozen snapshot of all
other blocks during a sweep.

\subsection lib_padm_nl_result Reading the result

Status, objective, and primal values are queried on the model exactly
as for any other optimizer; see \ref lib_milp_basics_status. The
objective reported by `get_best_obj()` is the *penalised* objective of
the last sweep when PADM did not drive the coupling violation to
zero; a solution with all coupling constraints satisfied up to
tolerance can be queried through `get_var_primal(...)` and verified
against the original (unpenalised) model.

PADM is a feasibility-oriented heuristic. idol reports
`Optimal / NotSpecified` once a sweep closes with all coupling
violations below the tolerance; it does not certify global
optimality.

\section lib_padm_nl_next Next Steps

- \ref lib_padm_bilevel — PADM applied to the strong-duality
  reformulation of a bilevel program, keeping the dual-feasibility
  equation exact while the KKT bilinearity is penalised.
