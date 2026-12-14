\page lib_bilevel_augmented_lagrangian Min-Max Problems with Binary Leaders via Augmented Lagrangian Dual and CCG
\brief Solve zero-sum bilevel problems with binary leaders and a mixed-integer follower.

\tableofcontents

This page shows how to solve min-max problems in which a leader takes binary decisions and a follower reacts by
solving a mixed-integer linear program. Such problems arise, e.g., in interdiction and as the adversarial problems of
two-stage robust optimization. We use `Bilevel::MinMax::AugmentedLagrangian`, which implements the Lagrangian dual
method of Subramanyam (2022) together with the correction of Lefebvre and Subramanyam (2025).

- A. Subramanyam (2022). A Lagrangian dual method for two-stage robust optimization with binary uncertainties.
  *Optimization and Engineering* 23(4), 1831–1871.
- H. Lefebvre and A. Subramanyam (2025). Correction to: A Lagrangian dual method for two-stage robust optimization
  with binary uncertainties. arXiv:2411.04307.

\section lib_bilevel_al_problem A First Problem: Knapsack Interdiction

A leader removes at most one of four items, after which a follower packs a knapsack of capacity 4 so as to maximize
its profit. The leader seeks to minimize this profit. With profits \f$p = (6, 5, 4, 3)\f$ and weights
\f$w = (3, 2, 2, 2)\f$, the problem can be cast as

\f[
\begin{aligned}
\min_{\xi, y}\quad & p^\top y \\
\text{s.t.}\quad & \textstyle\sum_{i=1}^4 \xi_i \le 1, \quad \xi \in \{0,1\}^4, \\
                 & y \in \arg\min_{y'} \left\{ -p^\top y' \;:\; w^\top y' \le 4,\; y'_i \le 1 - \xi_i \text{ for } i = 1,\dots,4,\; y' \in \{0,1\}^4 \right\},
\end{aligned}
\f]

in which \f$\xi_i = 1\f$ if item \f$i\f$ is removed and \f$y_i = 1\f$ if item \f$i\f$ is packed. Without
interdiction, the follower packs items 2 and 3 for a profit of 9. Removing item 2 is optimal and yields a profit of 7.

\section lib_bilevel_al_program The idol Program

```cpp
#include <iostream>
#include <vector>
#include "idol/modeling.h"
#include "idol/bilevel/modeling/Description.h"
#include "idol/bilevel/optimizers/MinMaxAugmentedLagrangian/MinMax_AugmentedLagrangian.h"
#include "idol/mixed-integer/optimizers/wrappers/Gurobi/Gurobi.h"

using namespace idol;

int main() {

    Env env;
    Model model(env);
    Bilevel::Description description(env);

    const std::vector<double> profit { 6., 5., 4., 3. };
    const std::vector<double> weight { 3., 2., 2., 2. };

    std::vector<Var> xi, y;
    LinExpr<Var> total_profit, follower_objective, total_weight, n_interdictions;
    for (unsigned int i = 0 ; i < 4 ; ++i) {
        xi.push_back(model.add_var(0, 1, Binary, 0, "xi_" + std::to_string(i)));
        y.push_back(model.add_var(0, 1, Binary, 0, "y_" + std::to_string(i)));
        description.make_lower_level(y[i]);

        const auto interdiction = model.add_ctr(y[i] + xi[i] <= 1);
        description.make_lower_level(interdiction);

        total_profit += profit[i] * y[i];
        follower_objective += -profit[i] * y[i];
        total_weight += weight[i] * y[i];
        n_interdictions += xi[i];
    }

    const auto capacity = model.add_ctr(total_weight <= 4);
    description.make_lower_level(capacity);
    description.set_lower_level_obj(follower_objective);

    model.add_ctr(n_interdictions <= 1);
    model.set_obj_expr(total_profit);

    model.use(Bilevel::MinMax::AugmentedLagrangian(description)
                      .with_master_optimizer(Gurobi())
                      .with_sub_problem_optimizer(Gurobi())
                      .with_exact_penalty(18));

    model.optimize();

    std::cout << "Status:    " << model.get_status() << '\n'
              << "Reason:    " << model.get_reason() << '\n'
              << "Objective: " << model.get_best_obj() << '\n'
              << "Bound:     " << model.get_best_bound() << '\n';
    for (const auto& var : xi) {
        std::cout << var.name() << " = " << model.get_var_primal(var) << '\n';
    }

    return 0;
}
```

The program prints

```
Status:    Optimal
Reason:    Proved
Objective: 7
Bound:     7
xi_0 = 0
xi_1 = 1
xi_2 = 0
xi_3 = 0
```

Since names are indexed from 0, `xi_1 = 1` removes item 2.

\subsection lib_bilevel_al_class Leader and follower

All variables and constraints belong to one `Model`. The `Bilevel::Description` marks those of the follower with
`make_lower_level` and sets the follower objective with `set_lower_level_obj`; all others belong to the leader, whose
objective is that of the model. We consider problems that can be cast as

\f[
\min_{\xi \in \Xi} \; g(\xi) - Q(\xi),
\qquad
Q(\xi) := \min_{y \in Y} \left\{ f(\xi, y) \;:\; W y + B \xi \ge h \right\},
\f]

in which \f$Q(\xi)\f$ denotes the optimal value of the follower for a given leader decision \f$\xi\f$. Constraints of
type \f$\le\f$ and \f$=\f$ are handled in the same way. We make the following assumptions.

- *Binary leader.* The leader variables are binary and the leader constraints, defining \f$\Xi\f$, only involve
  leader variables.
- *Linear follower.* The follower objective \f$f\f$ and constraints are linear, \f$Y\f$ is defined by bounds and
  integrality, integer follower variables are bounded, and \f$Q(\xi) > -\infty\f$ for every \f$\xi \in \Xi\f$.
  The optimizer throws an exception if it detects an unbounded follower problem.
- *Zero-sum.* The leader objective equals minus the follower objective up to a function \f$g\f$ of \f$\xi\f$ only.
  In the knapsack problem, \f$g = 0\f$.

\subsection lib_bilevel_al_method The method

The leader variables are removed from the follower constraints by introducing a copy \f$z \in [0,1]^n\f$ of \f$\xi\f$
whose deviation is penalized, which yields the augmented Lagrangian

\f[
L(\xi, \rho) := \min_{y \in Y,\ z \in [0,1]^n} \left\{ f(\xi, y) + \rho \lVert z - \xi \rVert_1 \;:\; W y + B z \ge h \right\}.
\f]

Observe that \f$L(\xi, \rho) \le Q(\xi)\f$ for every \f$\rho \ge 0\f$, since \f$z = \xi\f$ is feasible. We call
\f$\rho\f$ *exact* if equality holds for every \f$\xi \in \Xi\f$; a finite exact penalty always exists
(Subramanyam, 2022).

For a fixed \f$\rho\f$, dualizing the continuous part of the follower problem turns
\f$\min_\xi g(\xi) - L(\xi, \rho)\f$ into a two-stage robust problem in which the integer follower decisions play the
role of the uncertainty. We solve it by column-and-constraint generation (CCG), using
`Robust::ColumnAndConstraintGeneration`. Its master problem optimizes the leader decision against the follower
decisions found so far and is solved by the optimizer given to `with_master_optimizer`. Its sub-problem computes the
best follower decision for the current leader decision, a single-level MILP solved by the optimizer given to
`with_sub_problem_optimizer`.

\section lib_bilevel_al_penalty The Penalty Parameter

A penalty that is too small lets the follower deviate from \f$\xi\f$ and yields an optimistic value. Hence, the
optimizer reports `Optimal` only if \f$\rho\f$ is known to be exact, which happens in one of three ways.

\subsection lib_bilevel_al_declared Declared by the user

With `with_exact_penalty(rho)`, the penalty is declared exact and is neither modified nor checked. By Theorem 1 of
the correction, \f$\rho = u - \ell\f$ is exact if all data are integer and if the columns of \f$W\f$ for continuous
follower variables, together with the columns of \f$B\f$, form a totally unimodular matrix. Here, \f$u\f$ is an upper
bound on \f$\max_{\xi \in \Xi} Q(\xi)\f$ and \f$\ell\f$ a lower bound on \f$f\f$ over \f$\Xi \times Y\f$.

\htmlonly
<div class="example">
<div class="example-title">Example</div>
\endhtmlonly

In the knapsack problem, all follower variables are integer and \f$B\f$ has a single unit entry per column. The empty
knapsack gives \f$u = 0\f$ and the total profit gives \f$\ell = -18\f$, hence \f$\rho = 18\f$ is exact.

\htmlonly
</div>
\endhtmlonly

\subsection lib_bilevel_al_deduced Deduced by idol

Assume that every follower constraint \f$r\f$ involving a leader variable has its own slack variable, i.e., a
continuous variable which appears in no other follower constraint, can absorb any violation of constraint \f$r\f$,
and has coefficient \f$a_r\f$ and cost \f$c_r\f$. Shortage variables and the slack variables of a feasibility problem
are typical examples. Then, any deviation of \f$z\f$ from \f$\xi\f$ can be repaired at a bounded cost, and

\f[
\rho^\star := \max_j \sum_r \frac{\max(c_r, 0)}{|a_r|} \, |B_{rj}|
\f]

is exact. idol computes \f$\rho^\star\f$ whenever no penalty is given.

\subsection lib_bilevel_al_verified Checked by idol

Otherwise, the optimizer starts from the penalty given to `with_initial_penalty` or, by default, from the value
\f$u - \ell\f$ suggested by Subramanyam (2022). Once the CCG has converged to a leader decision \f$\tilde\xi\f$, it
proceeds as follows.

1. If the follower deviates from \f$\tilde\xi\f$ in \f$L(\tilde\xi, \rho)\f$, \f$\rho\f$ is doubled and the CCG is
   resumed.
2. The follower problem is solved at \f$\tilde\xi\f$, which gives the value of \f$\tilde\xi\f$.
3. The last master problem is solved with \f$\rho\f$ as a variable, which yields a valid lower bound (Lefebvre and
   Subramanyam, 2025, Theorem 5). If it matches the value of step 2, \f$\tilde\xi\f$ is optimal. Otherwise, \f$\rho\f$
   is set to the value found and the CCG is resumed.

Step 3 involves SOS1 constraints and is solved by the optimizer given to `with_verification_optimizer`, e.g., Gurobi
or CPLEX. Repeated solves on the same model start from the last penalty and from the follower decisions enumerated
so far, which remain valid after changes of right-hand sides, coefficients and objectives. This warm start is never
used as a proof: the penalty is checked again.

\htmlonly
<div class="example">
<div class="example-title">Example</div>
\endhtmlonly

Consider \f$\min_{\xi \in \{0,1\}} y\f$ such that \f$y \in \arg\min \{ -y' : y' + \xi \le 3/2,\ y' \in \{0,1\} \}\f$.
The leader chooses \f$\xi = 1\f$, which forces \f$y = 0\f$. The correction uses this problem to show that
\f$u - \ell = 1\f$ is not exact. With

```cpp
model.use(Bilevel::MinMax::AugmentedLagrangian(description)
                  .with_master_optimizer(Gurobi())
                  .with_sub_problem_optimizer(Gurobi())
                  .with_verification_optimizer(Gurobi())
                  .with_initial_penalty(1));
```

the penalty is doubled to 2, checked, and the optimizer reports `Optimal` with value 0.

\htmlonly
</div>
\endhtmlonly

\subsection lib_bilevel_al_unverified Without verification

With `with_penalty_verification(false)`, step 3 is skipped and the penalty is only adjusted locally: as in Algorithm 2
of the correction, it is doubled as soon as the follower deviates from the leader decision during the CCG. The
optimizer then reports the exact value of the returned leader decision, status `Feasible`, and no bound. The optimum
of the penalized problem is available through `get_estimated_bound()`, but it is only an estimate: since
\f$L(\xi, \rho) \le Q(\xi)\f$, it may be too optimistic when \f$\rho\f$ is not exact.

The estimate can be certified later. `save_certification_context()` stores a copy of the problem, the penalty, the
follower decisions \f$D\f$ and the leader decisions excluded for lack of follower response. Certifying this context
performs step 3 once: problem T is built over \f$D\f$ and solved, without solving the penalized problem again. This
only requires every leader decision to have a follower response in \f$D\f$; if this was not established during the
solve, the missing responses are added first. The bound of T is valid, and, if the penalty was not exact, its optimal
penalty is passed back with `update_from_certification()`. CCG uses this to certify upper bounds only when needed; see
\ref example_robust_ccg_sub.

\section lib_bilevel_al_feasibility Leader Decisions Without Follower Response

A leader decision is feasible only if the follower problem has a solution. Since the penalized problem is feasible for
every \f$\xi\f$, such decisions are first excluded. To this end, the optimizer solves the same problem with a slack
variable in each follower constraint and the total slack as follower objective, whose exact penalty is deduced as
above. Each leader decision with a positive minimal slack is cut off, and the optimizer reports `Infeasible` if no
decision remains. This check can be disabled with `with_follower_feasibility_check(false)` when every leader decision
admits a follower response.

\section lib_bilevel_al_status Status and Results

The optimizer reports `Optimal` only with a declared, deduced or checked exact penalty. The objective value is the
value \f$g(\xi) - Q(\xi)\f$ of the returned leader decision, and the primal values contain this decision and an
optimal follower response.

With `with_best_obj_stop(v)`, the optimizer returns as soon as a leader decision of value at most \f$v\f$ is found
and evaluated exactly, with status `Feasible` and reason `ObjLimit`, and without checking the penalty. CCG uses this to check the penalty
only at its last iteration; see \ref example_robust_ccg_sub.

The functions `get_last_penalty()`, `uses_exact_penalty()` and `get_n_no_good_cuts()` return the last penalty,
whether it was exact, and the number of excluded leader decisions.

\section lib_bilevel_al_next Next Steps

- \ref example_robust_ccg_sub uses this optimizer within CCG for a two-stage robust problem with binary uncertainty.
- \ref lib_bilevel_mixed_integer solves general mixed-integer bilevel problems with MibS.
- \ref lib_bilevel_linear covers linear bilevel problems, including `Bilevel::MinMax::Dualize`.
