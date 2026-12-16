\page lib_bilevel_mixed_integer Mixed-Integer Bilevel Optimization
\brief Solve a mixed-integer bilevel program with the MibS branch-and-cut backend.

\tableofcontents

The purpose of this page is to solve a mixed-integer bilevel program
with idol through `Bilevel::MibS`, which hands the problem to the
<a href="https://github.com/coin-or/MibS" target="_blank">MibS
branch-and-cut solver</a>.
It introduces the `Bilevel::MibS` factory and its minimum
configuration, and shows how to read the result.

Linear (LP-LP) bilevel programs can also be solved by KKT, strong
duality, or min–max dualization — see \ref lib_bilevel_linear.

\section lib_bilevel_mixedint_problem A First Mixed-Integer Bilevel Problem

Consider the instance of Moore and Bard (1990):

\f[
\begin{aligned}
\min_{x, y}\quad & -x - 10 y \\
\text{s.t.}\quad & y \in \arg\min_{y'}\;\bigl\{\, y' \;:\;
                   -25 x + 20 y' \le 30,\;
                   x + 2 y' \le 10,\;
                   2 x - y' \le 15,\;
                   2 x + 10 y' \ge 15,\;
                   y' \in \mathbb{Z}_{\ge 0} \,\bigr\}, \\
                 & x \in \mathbb{Z}_{\ge 0}.
\end{aligned}
\f]

Its optimum is \f$(x^\star, y^\star) = (2, 2)\f$ with value \f$-22\f$.

\section lib_bilevel_mixedint_program The idol Program

The following program builds the model, describes the leader/follower
split with `Bilevel::Description`, and solves by `Bilevel::MibS`.

```cpp
#include <iostream>
#include "idol/modeling.h"
#include "idol/bilevel/modeling/Description.h"
#include "idol/bilevel/optimizers/wrappers/MibS/MibS.h"

using namespace idol;

int main() {
    Env env;
    Model model(env);

    const auto x = model.add_var(0, Inf, Integer,  -1, "x");
    const auto y = model.add_var(0, Inf, Integer, -10, "y");

    const auto f1 = model.add_ctr(-25 * x + 20 * y <=  30, "f1");
    const auto f2 = model.add_ctr(     x +  2 * y <=  10, "f2");
    const auto f3 = model.add_ctr( 2 * x -      y <=  15, "f3");
    const auto f4 = model.add_ctr( 2 * x + 10 * y >=  15, "f4");

    Bilevel::Description description(env);
    description.set_lower_level_obj(y);
    description.make_lower_level(y);
    description.make_lower_level(f1);
    description.make_lower_level(f2);
    description.make_lower_level(f3);
    description.make_lower_level(f4);

    model.use(Bilevel::MibS(description).with_logs(true));
    model.optimize();

    std::cout << "Status:    " << model.get_status()     << '\n'
              << "Objective: " << model.get_best_obj()   << '\n'
              << "x = "        << model.get_var_primal(x) << '\n'
              << "y = "        << model.get_var_primal(y) << '\n';
    return 0;
}
```

The remaining paragraphs walk through the description and the MibS
factory.

\subsection lib_bilevel_mixedint_description Describing the leader and the follower

As in the linear case (\ref lib_bilevel_linear_description),
`Bilevel::Description` tags the follower's variables and constraints
with `make_lower_level(...)` and records the follower's objective
with `set_lower_level_obj(...)`. Everything untagged is leader.

Note that the leader's coefficients of `x` and `y` are set at variable
construction (`-1` and `-10`) via the fifth argument of `add_var`,
while the follower's objective coefficient of `y` is `+1` and is set
explicitly through `set_lower_level_obj(y)`. The two objectives coexist
on the same variable; the description routes each coefficient to the
right level.

\subsection lib_bilevel_mixedint_mibs Bilevel::MibS

`Bilevel::MibS(description)` constructs the MibS factory with the
leader/follower split described above. The attached solver runs
MibS's branch-and-cut in its default configuration; `with_logs(true)`
exposes MibS's own log on the console.

```cpp
model.use(Bilevel::MibS(description).with_logs(true));
```

idol must have been built with MibS support (CMake flag
`USE_MIBS=ON`); otherwise constructing the factory throws. The
automated installation script and the package-manager installs ship
MibS by default.

An independent single-level optimizer can be attached to the
`with_feasibility_checker(...)` hook; it is used by MibS to verify
candidate bilevel-feasible points:

```cpp
model.use(Bilevel::MibS(description).with_feasibility_checker(Gurobi()));
```

\subsection lib_bilevel_mixedint_result Reading the result

Status, objective, and primal values are queried on the model exactly
as for any other optimizer; see \ref lib_milp_basics_status. MibS
returns `Optimal / Proved` when it certifies optimality.

\section lib_bilevel_mixedint_next Next Steps

- \ref lib_bilevel_linear — linear (LP-LP) bilevel programs,
  solvable by KKT, strong duality, or min–max dualization.
- \ref lib_bilevel_augmented_lagrangian — zero-sum problems with binary
  leaders, by a nested CCG on an exact augmented Lagrangian.
- \ref lib_padm_bilevel — PADM applied to a bilevel reformulation
  when a pure MILP solve is not available.
