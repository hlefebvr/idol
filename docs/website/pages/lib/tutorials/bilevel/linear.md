\page lib_bilevel_linear Linear Bilevel Optimization
\brief Solve a linear bilevel program with idol by KKT reformulation, strong duality, or min–max dualization.

\tableofcontents

The purpose of this page is to solve a linear bilevel program
(LP leader, LP follower) with idol.
It introduces `Bilevel::Description`, the three bilevel single-level
reformulations shipped with idol
(`Bilevel::KKT`, `Bilevel::StrongDuality`, `Bilevel::MinMax::Dualize`),
and the composition operator that wires them to a MILP backend.

Mixed-integer followers are covered in \ref lib_bilevel_mixed_integer.

\section lib_bilevel_linear_problem A First Bilevel Problem

Consider the linear bilevel program of Kleinert (2021),

\f[
\begin{aligned}
\min_{x, y}\quad & x + 6 y \\
\text{s.t.}\quad & -x + 5 y \le 12.5, \\
                 & y \in \arg\min_{y'}\;\bigl\{\, -y' \;:\;
                    2 x - y' \ge 0,\;
                    -x - y' \ge -6,\;
                    -x + 6 y' \ge -3,\;
                    x + 3 y' \ge 3 \,\bigr\}, \\
                 & x \ge 0.
\end{aligned}
\f]

The follower is linear, so its KKT conditions are necessary and
sufficient; a single-level reformulation is exact.

\section lib_bilevel_linear_program The idol Program

The following program builds the model, describes the leader/follower
split with `Bilevel::Description`, attaches a KKT reformulation with
SOS1 complementarities, and solves.

```cpp
#include <iostream>
#include "idol/modeling.h"
#include "idol/bilevel/modeling/Description.h"
#include "idol/bilevel/optimizers/KKT/KKT.h"
#include "idol/mixed-integer/optimizers/wrappers/Gurobi/Gurobi.h"

using namespace idol;

int main() {
    Env env;
    Model model(env);

    const auto x = model.add_var(0,  Inf,  Continuous, 0, "x");
    const auto y = model.add_var(-Inf, Inf, Continuous, 0, "y");

    model.set_obj_expr(x + 6 * y);
    const auto f1 = model.add_ctr( 2 * x -     y >=  0, "f1");
    const auto f2 = model.add_ctr(-   x -     y >= -6, "f2");
    const auto f3 = model.add_ctr(-   x + 6 * y >= -3, "f3");
    const auto f4 = model.add_ctr(    x + 3 * y >=  3, "f4");
    model.add_ctr(-x + 5 * y <= 12.5);

    Bilevel::Description description(env);
    description.set_lower_level_obj(-y);
    description.make_lower_level(y);
    description.make_lower_level(f1);
    description.make_lower_level(f2);
    description.make_lower_level(f3);
    description.make_lower_level(f4);

    model.use(Bilevel::KKT(description)
                .with_sos1_constraints(true)
                .with_single_level_optimizer(Gurobi()));
    model.optimize();

    std::cout << "Status:    " << model.get_status()     << '\n'
              << "Objective: " << model.get_best_obj()   << '\n'
              << "x = "        << model.get_var_primal(x) << '\n'
              << "y = "        << model.get_var_primal(y) << '\n';
    return 0;
}
```

The remaining paragraphs walk through the description, the three
reformulations, and the composition operator.

\subsection lib_bilevel_linear_description Describing the leader and the follower

`Bilevel::Description` identifies which variables and which
constraints belong to the follower, and records the follower's
objective. Every variable or constraint not tagged is implicitly
part of the leader.

```cpp
Bilevel::Description description(env);
description.set_lower_level_obj(-y);
description.make_lower_level(y);
description.make_lower_level(f1);
// ...
```

The follower's objective must be set with `set_lower_level_obj`. The
leader's objective is the model's own objective expression.

\subsection lib_bilevel_linear_kkt Bilevel::KKT

`Bilevel::KKT` replaces the follower by its KKT conditions. The
resulting complementarities can be handled in three ways:

- `with_sos1_constraints(true)` — pair \f$(\lambda_i, s_i)\f$ as an
  SOS1 constraint; the attached MILP solver must support SOS1
  (Gurobi, CPLEX).
- big-M linearization — requires a `Reformulators::KKT::BoundProvider`
  supplying upper bounds on the dual variables and slacks:

  ```cpp
  class MyBounds : public Reformulators::KKT::BoundProvider {
  public:
      double get_ctr_dual_lb(const Ctr&)   override { return -1e3; }
      double get_ctr_dual_ub(const Ctr&)   override { return  1e3; }
      double get_ctr_slack_lb(const Ctr&)  override { return -1e3; }
      double get_ctr_slack_ub(const Ctr&)  override { return  1e3; }
      double get_var_lb_dual_ub(const Var&) override { return  1e3; }
      double get_var_ub_dual_lb(const Var&) override { return -1e3; }
      MyBounds* clone() const override { return new MyBounds(*this); }
  };

  MyBounds bounds;
  model.use(Bilevel::KKT(description)
              .with_bound_provider(bounds)
              .with_single_level_optimizer(Gurobi()));
  ```
- `with_kleinart_cuts(true)` adds the valid inequality of
  Kleinert et al. (2020) to the reformulation; it is on by default
  when every upper-level variable is bounded.

\subsection lib_bilevel_linear_strongduality Bilevel::StrongDuality

`Bilevel::StrongDuality` replaces the follower by the pair
(primal feasibility, dual feasibility, primal-dual equality). The
reformulation is bilinear in the lower-level duals and the follower's
right-hand side; it can be handed to a MIQP or nonlinear solver, or
combined with an outer method such as PADM
(see \ref lib_padm_bilevel):

```cpp
model.use(Bilevel::StrongDuality(description)
              .with_single_level_optimizer(Gurobi()));
```

\subsection lib_bilevel_linear_dualize Bilevel::MinMax::Dualize

`Bilevel::MinMax::Dualize` applies LP duality to the follower directly
(valid when the leader is a maximizer over a bounded uncertainty set
and the follower is a minimization LP). The resulting single-level
reformulation is linear in the leader's variables once bounds on the
follower duals are supplied through a bound provider.

```cpp
model.use(Bilevel::MinMax::Dualize(description)
              .with_bound_provider(bounds)
              .with_single_level_optimizer(Gurobi()));
```

\subsection lib_bilevel_linear_compose Composition

Each reformulation supports `operator+` for attaching the single-level
backend, which reads more naturally when the reformulation and the
solver are stated side by side:

```cpp
model.use(Bilevel::KKT(description) + Gurobi());
```

Equivalent to `Bilevel::KKT(description).with_single_level_optimizer(Gurobi())`.

\subsection lib_bilevel_linear_result Reading the result

Status, objective, and primal values are queried on the model exactly
as for any other optimizer; see \ref lib_milp_basics_status.
`model.get_var_primal(y)` returns the follower's response at the
leader's optimum.

\section lib_bilevel_linear_next Next Steps

- \ref lib_bilevel_mixed_integer — bilevel programs with an integer
  follower, solved by `Bilevel::MibS`.
- \ref lib_padm_bilevel — PADM applied to the strong-duality
  reformulation, useful when the bilinearity in the leader's
  right-hand side prevents a pure MILP solve.
