\page lib_milp_branch_and_bound Branch-and-Bound
\brief Solve a MILP with idol's native branch-and-bound.

\tableofcontents

The purpose of this page is to solve a mixed-integer linear program
with idol's native branch-and-bound and read its output.
It introduces the three required ingredients — a node optimizer, a
node-selection rule, and a branching rule — and shows how they plug
into the `BranchAndBound<NodeInfoT>` factory.

Extensions (callbacks, cuts, heuristics, presolve, custom node types)
are documented in the sub-pages listed at the bottom.

\section lib_milp_bnb_problem A First MILP

Consider the capacitated facility location problem, with facility
set \f$I\f$, customer set \f$J\f$, opening cost \f$f_i\f$, capacity
\f$q_i\f$, and allocation cost \f$c_{ij}\f$:

\f[
\begin{aligned}
\min_{x,y} \quad & \sum_{i\in I} f_i y_i + \sum_{i\in I}\sum_{j\in J} c_{ij} x_{ij} \\
\text{s.t.} \quad & \sum_{i\in I} x_{ij} = 1, && j \in J, \\
                  & \sum_{j\in J} x_{ij} \le q_i y_i, && i \in I, \\
                  & y_i \in \{0,1\},\; x_{ij} \ge 0.
\end{aligned}
\f]

We use a small instance with \f$|I|=2\f$ and \f$|J|=3\f$.

| | Fixed cost \f$f_i\f$ | Capacity \f$q_i\f$ |
|:-:|:-:|:-:|
| Facility 1 | 3 | 2 |
| Facility 2 | 4 | 3 |

| Allocation cost \f$c_{ij}\f$ | Customer 1 | Customer 2 | Customer 3 |
|:-:|:-:|:-:|:-:|
| Facility 1 | 2 | 3 | 1 |
| Facility 2 | 3 | 1 | 2 |

The LP relaxation value is \f$5.5\f$ and the integer optimum is
\f$7\f$, attained by opening facility 1 to serve customers 1 and 3,
and opening facility 2 to serve customer 2.

\section lib_milp_bnb_program The idol Program

The following program declares the model, attaches
`BranchAndBound`, and prints the solution.

```cpp
#include <iostream>
#include "idol/modeling.h"
#include "idol/mixed-integer/optimizers/wrappers/HiGHS/HiGHS.h"
#include "idol/mixed-integer/optimizers/branch-and-bound/BranchAndBound.h"
#include "idol/mixed-integer/optimizers/branch-and-bound/branching-rules/factories/MostInfeasible.h"
#include "idol/mixed-integer/optimizers/branch-and-bound/node-selection-rules/factories/BestBound.h"

using namespace idol;

int main() {
    const unsigned int                     n_facilities = 2;
    const unsigned int                     n_customers  = 3;
    const std::vector<double>              f            = { 3, 4 };
    const std::vector<double>              q            = { 2, 3 };
    const std::vector<std::vector<double>> c            = { { 2, 3, 1 }, { 3, 1, 2 } };

    Env env;
    Model model(env);

    auto y = model.add_vars(Dim<1>(n_facilities),              0, 1, Binary,     0, "y");
    auto x = model.add_vars(Dim<2>(n_facilities, n_customers), 0, 1, Continuous, 0, "x");

    model.set_obj_expr(
        idol_Sum(i, Range(n_facilities), f[i] * y[i]) +
        idol_Sum(i, Range(n_facilities),
            idol_Sum(j, Range(n_customers), c[i][j] * x[i][j]))
    );

    for (unsigned int j = 0; j < n_customers; ++j) {
        model.add_ctr(idol_Sum(i, Range(n_facilities), x[i][j]) == 1);
    }

    for (unsigned int i = 0; i < n_facilities; ++i) {
        model.add_ctr(idol_Sum(j, Range(n_customers), x[i][j]) <= q[i] * y[i]);
    }

    model.use(
        BranchAndBound()
            .with_node_optimizer(HiGHS::ContinuousRelaxation())
            .with_node_selection_rule(BestBound())
            .with_branching_rule(MostInfeasible())
    );
    model.optimize();

    std::cout << "Status:    " << model.get_status()   << '\n'
              << "Objective: " << model.get_best_obj() << '\n';
    return 0;
}
```

The program prints

```
Status:    Optimal
Objective: 7
```

The remaining paragraphs walk through the three ingredients and show
how to read the search result.

\subsection lib_milp_bnb_assembly Assembling the algorithm

`BranchAndBound<NodeInfoT>` is a factory templated on the per-node
metadata type. The default `DefaultNodeInfo` is sufficient for
standard LP-based branch-and-bound; custom node types are discussed
in \ref lib_milp_bnb_node_type.

Three fluent setters must be called before `Model::use`.

- `with_node_optimizer(...)` solves the LP relaxation at each node.
  Pass the continuous-relaxation factory of the solver you want to
  use, such as `HiGHS::ContinuousRelaxation()` or
  `GLPK::ContinuousRelaxation()`. Passing `HiGHS()` directly would
  solve each node as a full MIP, which defeats the purpose.
- `with_node_selection_rule(...)` chooses which active node is
  processed next; see \ref lib_milp_bnb_node_selection for the
  available rules.
- `with_branching_rule(...)` chooses which fractional variable to
  branch on; see \ref lib_milp_bnb_branching_rule.

Every model in idol is a minimization problem, so node LP values are
lower bounds and the incumbent value is an upper bound.

\subsection lib_milp_bnb_how How a node is processed

A node is a subproblem defined by branching decisions inherited from
its ancestors. The algorithm maintains the *active set*
\f$\mathcal{A}\f$ of unprocessed nodes, the *incumbent* (the best
feasible integer point found so far), and the *best bound* (the
smallest LP-relaxation value across active nodes, a valid lower bound
on the MILP optimum).

Each iteration picks a node from \f$\mathcal{A}\f$, solves its LP
relaxation, and applies one of four outcomes.

- The LP is infeasible: the node is **pruned**.
- The LP value is no better than the incumbent: the node is
  **pruned**.
- The LP optimum is integer-feasible: it replaces the **incumbent**.
- Otherwise, the LP optimum is fractional on some integer
  \f$x_j\f$, and the node is **branched**: the two children obtained
  by rounding \f$x_j\f$ down and up are inserted into \f$\mathcal{A}\f$.

The search stops when \f$\mathcal{A}\f$ is empty or the gap between
the best bound and the incumbent falls below the configured tolerance
(`tol_mip_relative_gap`, `tol_mip_absolute_gap`).

\htmlonly
<div class="example">
<div class="example-title">Example</div>
\endhtmlonly

Seven nodes have been created. Nodes 0, 2, 4 were branched; node 1
was pruned; node 3 is the incumbent; nodes 5 and 6 are still
unprocessed, so \f$\mathcal{A} = \{5, 6\}\f$.

\dot
digraph BranchAndBoundSchematic {
    rankdir=TB;
    bgcolor="transparent";
    node [shape=box, style="rounded,filled",
          fillcolor="#eef2ff", color="#2f42ff", fontcolor="#1e293b",
          fontname="Helvetica", fontsize=11, margin=0.14, penwidth=1.2];
    edge [color="#2f42ff", fontname="Helvetica", fontsize=10, penwidth=1.0];

    n0 [label="0", xlabel="root",
        fillcolor="#2f42ff", color="#1a2ecc", fontcolor="#ffffff"];
    n1 [label="1", xlabel="pruned by bound",
        style="rounded,filled,dashed",
        fillcolor="#e5e7eb", color="#94a3b8", fontcolor="#64748b"];
    n2 [label="2"];
    n3 [label="3", xlabel="incumbent",
        fillcolor="#c7d2fe", color="#1a2ecc", penwidth=2.4];
    n4 [label="4"];
    n5 [label="5",
        style="rounded,filled", fillcolor="#ffffff", color="#2f42ff"];
    n6 [label="6",
        style="rounded,filled", fillcolor="#ffffff", color="#2f42ff"];

    n0 -> n1;
    n0 -> n2;
    n2 -> n3;
    n2 -> n4;
    n4 -> n5;
    n4 -> n6;

    { rank=same; n1; n2; }
    { rank=same; n3; n4; }
    { rank=same; n5; n6; }
}
\enddot

\htmlonly
</div>
\endhtmlonly

\subsection lib_milp_bnb_results Reading the result

Status, objective and primal values are queried on the model exactly
as for any other optimizer (see \ref lib_milp_basics_status). In
addition, branch-and-bound exposes the best bound obtained when the
search terminated.

```cpp
std::cout << "Objective:  " << model.get_best_obj()                   << '\n';
std::cout << "Best bound: " << model.get_best_bound()                 << '\n';
std::cout << "Rel. gap:   " << model.optimizer().get_relative_gap()   << '\n';
```

When the algorithm stops on a tolerance rather than because
\f$\mathcal{A}\f$ became empty, the status is `Feasible` (with a
reason such as `TimeLimit` or `NodeLimit`); when it stops because the
remaining search space was fully fathomed, the status is `Optimal`.

\section lib_milp_bnb_next Next Steps

- \subpage lib_milp_bnb_node_selection — pick which active node is
  processed next.
- \subpage lib_milp_bnb_branching_rule — pick which fractional
  variable to branch on.
- \subpage lib_milp_bnb_callbacks — inject custom logic at node
  events.
- \subpage lib_milp_bnb_cutting_planes — add valid inequalities and
  lazy constraints.
- \subpage lib_milp_bnb_heuristics — submit candidate incumbents.
- \subpage lib_milp_bnb_presolve — simplify the model before and
  during the search.
- \subpage lib_milp_bnb_node_type — attach per-node algorithmic
  metadata.
- \subpage lib_milp_bnb_strategy_comparison — qualitative comparison
  of the main rules.
- \subpage lib_milp_bnb_options — node evaluation, plunging, root
  checkpoint, solution pool, subtree exploration, parallel exploration,
  logging.

\page lib_milp_bnb_node_selection Node Selection Rules
\brief Decide which active node is processed next.

\tableofcontents

The node-selection rule returns the next node from the set of active
nodes. Different rules trade off bound improvement, speed to a first
incumbent, and memory consumption. A rule is attached with
`with_node_selection_rule`.

| Rule              | Objective                                                          |
|-------------------|--------------------------------------------------------------------|
| **Best Bound**    | Pick the node with the smallest relaxation value.                  |
| **Best Estimate** | Combine the relaxation value with an integrality-infeasibility term. |
| **Breadth First** | Explore level by level.                                            |
| **Depth First**   | Explore one root-to-leaf path before backtracking.                 |
| **Worst Bound**   | Pick the node with the largest relaxation value.                   |

\section lib_milp_bnb_node_selection_BestBound Best Bound

Selects the active node

\f[
    v^\star \in \arg\min_{v \in \mathcal{A}} z_v,
\f]

where \f$z_v\f$ is the relaxation value at node \f$v\f$. The induced
global lower bound is \f$\min_{v \in \mathcal{A}} z_v\f$, which is the
tightest bound available from the current tree. This strategy
minimises the number of nodes required to prove optimality but may
retain a large active set in memory.

```cpp
branch_and_bound.with_node_selection_rule(BestBound());
```

\section lib_milp_bnb_node_selection_BestEstimate Best Estimate

Introduced by
<a href="https://doi.org/10.1287/mnsc.20.5.736">Forrest et al. (1974)</a>
under the name *best projection*, this rule picks the node minimising

\f[
    s_v = z_v + (\bar z - z_0)\,\frac{I_v}{I_0},
\f]

where \f$z_v, I_v\f$ are the relaxation value and the sum of
integrality infeasibilities at node \f$v\f$, \f$z_0, I_0\f$ are their
root-node counterparts, and \f$\bar z\f$ is the incumbent value. The
ratio \f$(\bar z - z_0)/I_0\f$ estimates how much the objective
degrades per unit of infeasibility, so \f$s_v\f$ projects the value of
the best integer solution below \f$v\f$. In the absence of an
incumbent, or when the root solution has no integrality infeasibility
(e.g., it was rejected by a callback), the rule
falls back to `BestBound`. It works with `DefaultNodeInfo`.

```cpp
branch_and_bound.with_node_selection_rule(BestEstimate());
```

\section lib_milp_bnb_node_selection_BreadthFirst Breadth First

Processes every node at depth \f$d\f$ before moving to depth \f$d+1\f$.
The first integer-feasible node reached has minimum depth, but
optimality is not guaranteed at that point. Memory consumption grows
exponentially with depth.

```cpp
branch_and_bound.with_node_selection_rule(BreadthFirst());
```

\section lib_milp_bnb_node_selection_DepthFirst Depth First

Follows one root-to-leaf path before backtracking. Because each step
restricts a single variable, a feasible point is typically reached in
\f$O(n)\f$ LP solves, where \f$n\f$ is the number of integer variables.
The global lower bound improves slowly, so the rule is well suited to
locating a first incumbent but inefficient at proving optimality.

```cpp
branch_and_bound.with_node_selection_rule(DepthFirst());
```

\section lib_milp_bnb_node_selection_WorstBound Worst Bound

Selects the node with the largest relaxation value. Mostly a baseline
for experimental comparisons.

```cpp
branch_and_bound.with_node_selection_rule(WorstBound());
```

\section lib_milp_bnb_node_selection_writing Writing a Custom Node Selection Rule

A custom rule derives from `NodeSelectionRule<NodeInfoT>` and returns
an iterator into the `NodeSet<Node<NodeInfoT>>` passed to
`operator()`. Two ordered views are exposed: `by_objective_value()`
and `by_level()`. The returned iterator must belong to one of these
views, because the branch-and-bound engine erases the selected node
through that iterator.

The rule is produced by a `NodeSelectionRuleFactory<NodeInfoT>`, which
is cloned when the enclosing `BranchAndBound` factory is cloned. A
custom factory must therefore implement both `operator()` and
`clone()`. The following rule selects the deepest active node.

```cpp
template<class NodeInfoT>
class DeepestNodeSelection : public NodeSelectionRule<NodeInfoT> {
public:
    explicit DeepestNodeSelection(Optimizers::BranchAndBound<NodeInfoT>& parent)
        : NodeSelectionRule<NodeInfoT>(parent) {}

    typename NodeSet<Node<NodeInfoT>>::const_iterator
    operator()(const NodeSet<Node<NodeInfoT>>& active_nodes) override {
        auto result = active_nodes.by_level().end();
        --result;
        return result;
    }
};

template<class NodeInfoT>
class DeepestNodeSelectionFactory : public NodeSelectionRuleFactory<NodeInfoT> {
public:
    NodeSelectionRule<NodeInfoT>*
    operator()(Optimizers::BranchAndBound<NodeInfoT>& parent) const override {
        return new DeepestNodeSelection<NodeInfoT>(parent);
    }

    DeepestNodeSelectionFactory* clone() const override {
        return new DeepestNodeSelectionFactory(*this);
    }
};
```

The custom factory is passed to the algorithm like any built-in rule.

```cpp
branch_and_bound.with_node_selection_rule(
    DeepestNodeSelectionFactory<DefaultNodeInfo>()
);
```

\page lib_milp_bnb_branching_rule Branching Rules
\brief Split a fractional node into two children.

\tableofcontents

Let \f$x^\star\f$ be the relaxation point at a node and let
\f$x_j^\star \notin \mathbb{Z}\f$ with \f$j\f$ an integer variable. The
branching rule selects such a \f$j\f$ and creates two children,

\f[
    x_j \le \lfloor x_j^\star \rfloor, \qquad
    x_j \ge \lceil x_j^\star \rceil,
\f]

that inherit the parent's bounds and add one new bound each. The
*integrality infeasibility* of a fractional \f$x_j^\star\f$ is

\f[
    f_j = \min\bigl(x_j^\star - \lfloor x_j^\star \rfloor,\;
                    \lceil x_j^\star \rceil - x_j^\star\bigr)
    \in (0, 0.5\,].
\f]

A large \f$f_j\f$ indicates a variable that is far from being integer.
The rules below differ in how they rank fractional variables.

| Rule                       | Selection                                                       |
|----------------------------|-----------------------------------------------------------------|
| **First Infeasible Found** | First fractional variable in model order.                       |
| **Least Infeasible**       | Fractional variable with the smallest \f$f_j\f$.                |
| **Most Infeasible**        | Fractional variable with the largest \f$f_j\f$.                 |
| **Pseudo Cost**            | Variable with the highest historical bound improvement estimate. |
| **Strong Branching**       | Variable with the highest actual bound improvement under trial relaxations. |
| **Uniformly Random**       | Random fractional variable.                                     |

\section lib_milp_bnb_branching_rule_FirstInfeasibleFound First Infeasible Found

Selects the first \f$j\f$ (in model order) with \f$f_j > 0\f$. Cheap
and arbitrary; typically produces the largest trees.

```cpp
branch_and_bound.with_branching_rule(FirstInfeasibleFound());
```

\section lib_milp_bnb_branching_rule_LeastInfeasible Least Infeasible

Selects \f$j^\star \in \arg\min_{f_j > 0} f_j\f$. The rationale is that
rounding this variable is "almost free" and may yield integer-feasible
children. In practice the induced LP bounds often change little.

```cpp
branch_and_bound.with_branching_rule(LeastInfeasible());
```

\section lib_milp_bnb_branching_rule_MostInfeasible Most Infeasible

Selects \f$j^\star \in \arg\max_{f_j > 0} f_j\f$. Branching on a highly
fractional variable disturbs the LP solution the most and tends to
produce a larger bound improvement in at least one child.

```cpp
branch_and_bound.with_branching_rule(MostInfeasible());
```

\section lib_milp_bnb_branching_rule_PseudoCost Pseudo Cost Branching

Pseudo-cost branching estimates, from past branching observations, the
bound improvement produced by each candidate variable. For a candidate
\f$x_j\f$ with current fractional value \f$x_j^\star\f$, two directional
scores are computed,

\f[
    s_j^{\mathrm{ub}}
    = (x_j^\star - \lfloor x_j^\star \rfloor)
      \frac{\sum_{k \in K_j^{\mathrm{ub}}} \Delta z_{kj}^{\mathrm{ub}}}
           {n_j^{\mathrm{ub}}}, \qquad
    s_j^{\mathrm{lb}}
    = (\lceil x_j^\star \rceil - x_j^\star)
      \frac{\sum_{k \in K_j^{\mathrm{lb}}} \Delta z_{kj}^{\mathrm{lb}}}
           {n_j^{\mathrm{lb}}},
\f]

where \f$K_j^{\mathrm{ub}}, K_j^{\mathrm{lb}}\f$ index past observations
for each direction, \f$n_j^{\mathrm{ub}}, n_j^{\mathrm{lb}}\f$ are their
cardinalities, and \f$\Delta z_{kj}^{\mathrm{ub}}, \Delta z_{kj}^{\mathrm{lb}}\f$
are the observed bound improvements per unit change in \f$x_j\f$. A
direction with no observation yet substitutes the average available
directional score over the other candidates, or zero if none exists.

The two directional scores are combined through one of

\f[
    s_j^{\mathrm{lin}}
      = (1 - \alpha)\,\min\{s_j^{\mathrm{ub}}, s_j^{\mathrm{lb}}\}
      + \alpha\,\max\{s_j^{\mathrm{ub}}, s_j^{\mathrm{lb}}\},
\qquad
    s_j^{\mathrm{prod}}
      = \min\{\varepsilon, s_j^{\mathrm{ub}}\}\,
        \min\{\varepsilon, s_j^{\mathrm{lb}}\}.
\f]

The linear combiner defaults to \f$\alpha = 1/16\f$; the product
combiner caps each directional score at \f$\varepsilon = 10^{-5}\f$,
so once both scores exceed \f$\varepsilon\f$ the combined score
saturates at \f$\varepsilon^2\f$. The candidate with the largest
combined score is selected.

```cpp
branch_and_bound.with_branching_rule(PseudoCost());
```

The current `PseudoCost` factory uses `NodeScoreFunctions::Linear()`
with its default \f$\alpha = 1/16\f$; the public score-function
configuration described next is currently exposed by
`StrongBranching`, not by `PseudoCost`.

\section lib_milp_bnb_branching_rule_StrongBranching Strong Branching

Strong branching estimates the bound improvement by actually solving
the two relaxations induced by each candidate. For each candidate
\f$x_j\f$, two temporary node-information objects are constructed and
their relaxations are solved; these trials are not inserted into the
active tree and are distinct from the children created after selection.
Writing \f$z_v\f$ for the parent's bound, the directional gains are

\f[
    g_j^{\mathrm{ub}} = z_j^{\mathrm{ub}} - z_v, \qquad
    g_j^{\mathrm{lb}} = z_j^{\mathrm{lb}} - z_v,
\f]

where the upper-bound trial imposes \f$x_j \le \lfloor x_j^\star\rfloor\f$
and the lower-bound trial imposes \f$x_j \ge \lceil x_j^\star\rceil\f$.
The two gains are combined with the configured `NodeScoreFunction`
(linear or product, as above). Strong branching uses the product
combiner by default.

\subsection lib_milp_bnb_branching_rule_StrongBranching_full Full Strong Branching

Two trial relaxations are solved for every fractional candidate at
every branching decision.

```cpp
branch_and_bound.with_branching_rule(StrongBranching());
```

\subsection lib_milp_bnb_branching_rule_StrongBranching_restricted Restricted Strong Branching

The candidate set is first reduced to the \f$K\f$ variables preferred
by an auxiliary branching rule, and strong branching is applied to
that subset. The auxiliary rule defaults to most-infeasible.

```cpp
branch_and_bound.with_branching_rule(
    StrongBranching().with_max_n_variables(10)
);
```

\subsection lib_milp_bnb_branching_rule_StrongBranching_phases Strong Branching with Phases

Different variants of strong branching can be combined according to
the current node depth. The following configuration applies full
strong branching at depths \f$\le 3\f$, then switches to restricted
strong branching with \f$K = 30\f$ and an iteration limit of \f$20\f$
on the node optimizer at deeper nodes.

```cpp
auto strong_branching = StrongBranching();
strong_branching.add_phase(
    StrongBranchingPhases::WithNodeOptimizer(),
    std::numeric_limits<unsigned int>::max(),
    3
);
strong_branching.add_phase(
    StrongBranchingPhases::WithIterationLimit(20),
    30,
    std::numeric_limits<unsigned int>::max()
);

branch_and_bound.with_branching_rule(strong_branching);
```

If no phase is triggered at a given depth, full strong branching is
applied.

\subsection lib_milp_bnb_branching_rule_scoring Changing the Scoring Function

The combiner is selected through `with_node_scoring_function`. The
public implementations are `NodeScoreFunctions::Linear`, which takes
an optional \f$\alpha\f$ (default \f$1/16\f$), and
`NodeScoreFunctions::Product`, which takes an optional
\f$\varepsilon\f$ (default \f$10^{-5}\f$). `StrongBranching` uses the
product combiner by default and works with `DefaultNodeInfo`.

```cpp
auto strong_branching = StrongBranching();
strong_branching.with_node_scoring_function(NodeScoreFunctions::Linear(0.1));
```

\section lib_milp_bnb_branching_rule_UniformlyRandom Uniformly Random Branching

Selects a branching variable uniformly at random among the fractional
candidates. Used as a baseline.

```cpp
branch_and_bound.with_branching_rule(UniformlyRandom());
```

\section lib_milp_bnb_branching_rule_BranchingWithPriority Branching with Priorities

Variables are grouped into priority batches; within each batch a
standard branching rule is applied, and higher-priority batches are
exhausted before lower ones.

```cpp
std::vector<Var> high_priority = { x[0], x[1], x[3] };
std::vector<Var> low_priority  = { x[4], x[5], x[6] };

auto branching_with_priority = BranchingWithPriority();
branching_with_priority.add_branching_rule(
    StrongBranching(high_priority.begin(), high_priority.end())
);
branching_with_priority.add_branching_rule(
    MostInfeasible(low_priority.begin(), low_priority.end())
);

branch_and_bound.with_branching_rule(branching_with_priority);
```

The first batch uses full strong branching on the high-priority
variables; once those are integer, the second batch applies most
infeasible on the low-priority variables.

\section lib_milp_bnb_branching_rule_writing Writing a Custom Branching Rule

A custom branching rule derives from `BranchingRule<NodeInfoT>`. It
decides whether a solved node is valid in `is_valid` and, when invalid,
allocates the information objects for its children in
`create_child_nodes`. Ownership of the returned pointers is
transferred to the branch-and-bound tree. The optional hooks
`initialize`, `on_node_solved`, and `on_nodes_have_been_created`
support state-maintaining strategies.

Most MILP rules reuse `BranchingRules::VariableBranching<NodeInfoT>`,
which handles the integrality check, creates the children imposing
\f$x_j \ge \lceil x_j^\star \rceil\f$ and
\f$x_j \le \lfloor x_j^\star \rfloor\f$, and selects the candidate with
the largest score. A derived class need only implement
`scoring_function`. Its factory derives from
`BranchingRuleFactory<NodeInfoT>`. The following rule scores a
fractional variable by its distance to the nearest integer.

```cpp
template<class NodeInfoT>
class FractionalityBranching
    : public BranchingRules::VariableBranching<NodeInfoT> {
public:
    FractionalityBranching(
        const Optimizers::BranchAndBound<NodeInfoT>& parent,
        std::list<Var> candidates
    ) : BranchingRules::VariableBranching<NodeInfoT>(parent, std::move(candidates)) {}

    std::list<std::pair<Var, double>> scoring_function(
        const std::list<Var>& variables,
        const Node<NodeInfoT>& node
    ) override {
        std::list<std::pair<Var, double>> result;
        for (const auto& var : variables) {
            const double value = node.info().primal_solution().get(var);
            result.emplace_back(var, std::abs(value - std::round(value)));
        }
        return result;
    }
};

template<class NodeInfoT>
class FractionalityBranchingFactory
    : public BranchingRuleFactory<NodeInfoT> {
public:
    BranchingRule<NodeInfoT>* operator()(
        const Optimizers::BranchAndBound<NodeInfoT>& parent
    ) const override {
        std::list<Var> candidates;
        for (const auto& var : parent.parent().vars()) {
            if (parent.parent().get_var_type(var) != Continuous) {
                candidates.emplace_back(var);
            }
        }
        return new FractionalityBranching<NodeInfoT>(parent, std::move(candidates));
    }

    FractionalityBranchingFactory* clone() const override {
        return new FractionalityBranchingFactory(*this);
    }
};
```

The factory is passed to the algorithm directly.

```cpp
branch_and_bound.with_branching_rule(
    FractionalityBranchingFactory<DefaultNodeInfo>()
);
```

\page lib_milp_bnb_callbacks Callbacks
\brief Observe and modify the search at specific events.

\tableofcontents

A callback observes the search and may modify it at specific points in
the node lifecycle. Any number of callback factories can be registered
with `BranchAndBound::add_callback`; the algorithm instantiates and
owns the callback strategies when it is attached to a model.

Three events are emitted after a node LP relaxation with solution
\f$x^\star\f$ and value \f$z_v\f$ has been solved.

| Event              | Condition                                                           | Allowed action                                   |
|:-------------------|:--------------------------------------------------------------------|:-------------------------------------------------|
| `InvalidSolution`  | some \f$x_j^\star \notin \mathbb{Z}\f$                              | Add a user cut, set a proven bound, or terminate. |
| `IncumbentSolution`| \f$x^\star\f$ is integer-feasible and \f$f(x^\star) < z_{\mathrm{ub}}\f$ | Reject with a lazy cut, or accept as incumbent. |
| `PrunedSolution`   | \f$z_v \ge z_{\mathrm{ub}}\f$, or the node LP is infeasible, or an objective limit was reached | Read-only inspection; cuts are not accepted.    |

The value `NodeLoaded` belongs to the generic `CallbackEvent`
enumeration but is not emitted by the current `BranchAndBound`
implementation.

\section lib_milp_bnb_callbacks_specific Writing a Branch-and-Bound-Specific Callback

A branch-and-bound-specific callback derives from
`BranchAndBoundCallback<NodeInfoT>`. Its `operator()` receives the
event and can inspect `node()`, `original_model()`, `time()`,
`best_bound()`, `best_obj()`, and `node_count()`. During events
associated with a solved tree node, `relaxation()` provides read-only
access to the current node relaxation. The callback can submit user
or lazy cuts, add a local variable-branching decision, submit a
candidate node-information object, submit a proven bound, or call
`terminate()`.

The callback is paired with a
`BranchAndBoundCallbackFactory<NodeInfoT>` implementing `operator()`
and `clone()`. The following callback stops after a prescribed number
of solved nodes.

```cpp
template<class NodeInfoT>
class NodeLimitCallback : public BranchAndBoundCallback<NodeInfoT> {
    unsigned int m_limit;
public:
    explicit NodeLimitCallback(unsigned int limit) : m_limit(limit) {}

protected:
    void operator()(CallbackEvent) override {
        if (this->node_count() >= m_limit) {
            this->terminate();
        }
    }
};

template<class NodeInfoT>
class NodeLimitCallbackFactory
    : public BranchAndBoundCallbackFactory<NodeInfoT> {
    unsigned int m_limit;
public:
    explicit NodeLimitCallbackFactory(unsigned int limit) : m_limit(limit) {}

    BranchAndBoundCallback<NodeInfoT>* operator()() override {
        return new NodeLimitCallback<NodeInfoT>(m_limit);
    }

    NodeLimitCallbackFactory* clone() const override {
        return new NodeLimitCallbackFactory(*this);
    }
};

void add_node_limit_callback(BranchAndBound<DefaultNodeInfo>& branch_and_bound) {
    branch_and_bound.add_callback(NodeLimitCallbackFactory<DefaultNodeInfo>(1000));
}
```

\section lib_milp_bnb_callbacks_universal Writing a Universal Callback

A universal callback derives from `Callback` and is produced by a
`CallbackFactory`. It uses the same `CallbackEvent` values but does
not expose the B&B-specific `Node<NodeInfoT>` or `relaxation()`. It
provides `primal_solution()`, the original model, bounds, elapsed
time, node count, cut and heuristic-solution submission, and
termination. This makes a universal callback compatible with any
optimizer that implements the generic callback interface.

Passing a `CallbackFactory` to `BranchAndBound::add_callback`
automatically wraps it in `CallbackAsBranchAndBoundCallback<NodeInfoT>`.
Built-in factories such as `ReducedCostFixing`, `UserCutCallback`,
`LazyCutCallback`, and `Heuristics::SimpleRounding` use this interface.

\page lib_milp_bnb_cutting_planes Cutting Planes
\brief Tighten relaxations and separate omitted constraints.

\tableofcontents

A linear inequality \f$a^\top x \le b\f$ is a *valid inequality* for
a MILP when it is satisfied by every integer-feasible point. Adding a
valid inequality to the LP relaxation tightens the relaxation bound
without removing any feasible solution. Two complementary roles are
supported.

- A **user cut** is a valid inequality separated at `InvalidSolution`
  with the aim of strengthening the LP relaxation. Dropping a user cut
  at any time preserves correctness of the MILP solution.
- A **lazy cut** encodes a constraint of the original problem that was
  omitted from the initial formulation (typically because the family
  is exponentially large). It is separated at `IncumbentSolution` when
  an integer candidate \f$x^\star\f$ violates it, which rejects the
  candidate and triggers re-optimization. A lazy cut must remain
  active once added.

Cuts are submitted from callbacks as temporary linear constraints,
through `add_user_cut` and `add_lazy_cut` on both callback interfaces.

\section lib_milp_bnb_cutting_planes_cut_pool The Cut Pool

User cuts pass through the branch-and-bound `CutPool`. The pool
rejects duplicate or nearly parallel cuts, keeps accepted cuts
available at later nodes, recycles violated cuts before branching, and
periodically removes inactive cuts from the current relaxation. An
accepted or recycled user cut triggers a re-optimization of the node
relaxation before branching. The pool is owned by the branch-and-bound
optimizer and shared across nodes; it is not stored as per-node
metadata.

Lazy cuts do not currently pass through the pool. The implementation
adds them directly to the first relaxation.

\section lib_milp_bnb_cutting_planes_cgl Using the Coin-OR Cut Generation Library

When idol is built with Cgl support, `CglCutCallback<NodeInfoT>`
separates standard Cgl families at `InvalidSolution` events and submits
accepted inequalities as user cuts.

```cpp
branch_and_bound.add_callback(CglCutCallback());
```

The default configuration includes cover, flow-cover, zero-half,
mixed-integer-rounding, and residual-capacity generators. If idol was
not linked with Cgl, initialization of this callback throws.

\section lib_milp_bnb_cutting_planes_user_cuts Adding Your Own User Cuts

A user cut separates \f$x^\star\f$ at `InvalidSolution`. The following
universal callback separates the valid inequality \f$x + y \le 1\f$
whenever the current relaxation violates it.

```cpp
class MyUserCutCallback : public Callback {
    Var m_x;
    Var m_y;
public:
    MyUserCutCallback(Var x, Var y) : m_x(x), m_y(y) {}

protected:
    void operator()(CallbackEvent event) override {
        if (event != InvalidSolution) {
            return;
        }
        const auto point = primal_solution();
        if (point.get(m_x) + point.get(m_y) > 1) {
            add_user_cut(m_x + m_y <= 1);
        }
    }
};
```

A `CallbackFactory` wraps the strategy before it is passed to
`BranchAndBound::add_callback`. When the separation is expressed as
an optimization model, the built-in `UserCutCallback` factory handles
this wiring and requires a separation optimizer configured through
`with_separation_optimizer`.

\section lib_milp_bnb_cutting_planes_lazy_cuts Adding Your Own Lazy Cuts

A lazy cut is separated at `IncumbentSolution`. A violated lazy cut
rejects the candidate and triggers re-optimization. The pattern is
identical to the user-cut example above, with `IncumbentSolution` as
the triggering event and `add_lazy_cut` as the submission call.

The built-in `LazyCutCallback` expresses separation as an auxiliary
optimization model. It is configured with the separation model, a
`GenerationPattern<Ctr>`, an optional constraint type, and an
optimizer through `with_separation_optimizer`. Its strategy fires only
at `IncumbentSolution`.

\page lib_milp_bnb_heuristics Heuristics
\brief Propose candidate incumbent solutions during the search.

\tableofcontents

A primal heuristic constructs or repairs a candidate solution
\f$\hat x\f$ without solving the MILP exactly. If \f$\hat x\f$ is
integer-feasible and \f$f(\hat x) < z_{\mathrm{ub}}\f$, it becomes the
new incumbent and tightens the upper bound, which in turn enables
additional pruning. A heuristic does not affect the lower bound or the
optimality guarantee; it only accelerates convergence.

Universal callbacks submit a `PrimalPoint` with
`submit_heuristic_solution`; a `BranchAndBoundCallback<NodeInfoT>`
instead transfers ownership of a `NodeInfoT*` whose primal solution
has been filled in. Submission is a proposal. The optimizer first
rejects a candidate whose stored objective exceeds the incumbent, then
invokes `IncumbentSolution` callbacks; a lazy cut added by any such
callback rejects the candidate, otherwise it is stored as the new
incumbent. The current path does not independently verify the
candidate against the model constraints or the branching rule's
validity test; constructing a feasible candidate is the submitting
heuristic's responsibility.

For the default node type, a branch-and-bound-specific callback
submits a point as follows.

```cpp
auto* candidate = new DefaultNodeInfo();
candidate->set_primal_solution(std::move(point));
submit_heuristic_solution(candidate); // ownership transferred
```

The built-in heuristic factories — `Heuristics::SimpleRounding`,
`Heuristics::LocalMIP`, `Heuristics::RENS` — are callbacks and are
registered with `add_callback`.

```cpp
branch_and_bound.add_callback(Heuristics::LocalMIP());
```

\page lib_milp_bnb_presolve Presolve
\brief Simplify the model before and during the search.

\tableofcontents

Presolve analyses the model to simplify it and reduce the search
space, typically by tightening variable bounds, removing redundant
rows, or fixing variables. A presolver is attached with
`add_presolver`. Presolvers run in registration order; repeatable
presolvers are revisited in that order until a pass makes no change
or a pass limit of 200 is reached. Nonrepeatable presolvers, such as
`StandardScaling`, run only on their first scheduled visit. Reaching
the pass limit is not a proof of infeasibility. Each optimization
starts from a fresh copy of the current original model; the original
model and its object versions remain unchanged.

```cpp
branch_and_bound.add_presolver(Presolvers::OneRowBoundTightening());
```

A survey of MIP presolve is given by
<a href="https://doi.org/10.1287/ijoc.2018.0857">Achterberg et al. (2019)</a>.

\section lib_milp_bnb_presolve_BoundRounding Bound Rounding

`BoundRounding` rounds the bounds of integer and binary variables
outward to the nearest integer. It is useful in combination with other
presolvers that modify variable bounds.

```cpp
branch_and_bound.add_presolver(Presolvers::BoundRounding());
```

\section lib_milp_bnb_presolve_OneRowBoundTightening One-Row Bound Tightening

One-row bound tightening derives variable bounds from each linear
constraint individually. For a row

\f[
    A_{iS}\,x_S + a_{ik}\,x_k \le b_i,
\f]

with \f$S = \mathrm{supp}(A_{i\cdot}) \setminus \{k\}\f$ and
\f$a_{ik} \ne 0\f$, the residual activity is

\f[
    \ell_{iS} = \inf \{\, A_{iS}\,x_S \,\}.
\f]

Depending on the sign of \f$a_{ik}\f$, the bound of \f$x_k\f$ is
tightened,

\f[
    a_{ik} > 0: \quad u_k \leftarrow \min\Big\{ u_k,\; \tfrac{b_i - \ell_{iS}}{a_{ik}} \Big\}, \qquad
    a_{ik} < 0: \quad \ell_k \leftarrow \max\Big\{ \ell_k,\; \tfrac{b_i - \ell_{iS}}{a_{ik}} \Big\}.
\f]

Computing the residual activity without the target variable allows a
bound to be derived even when \f$x_k\f$ is the row's only infinite
contributor. Feasibility and integrality tolerances control accepted
improvements and safe rounding; no fixed coefficient or bound-magnitude
threshold is hardcoded. Integer bounds are rounded outward, so
`BoundRounding` is still useful downstream.

\section lib_milp_bnb_presolve_scaling Row and Column Scaling

`StandardScaling` performs geometric row scaling by default; column
scaling is enabled explicitly.

```cpp
branch_and_bound.add_presolver(
    Presolvers::StandardScaling()
        .with_row_scaling(true)
        .with_column_scaling(true)
);
```

The convention is

\f[
    x = D z, \qquad \widetilde A = R A D, \qquad
    \widetilde b = R b, \qquad \widetilde c = D c,
\f]

with \f$R\f$ and \f$D\f$ positive diagonal matrices. The method
`get_row_scale(c)` returns the row divisor \f$s_i\f$, i.e.
\f$R_{ii} = 1/s_i\f$; the method `get_column_scale(x)` returns
\f$D_{jj}\f$. Factors are bounded powers of two. Finite bounds are
divided by \f$D_{jj}\f$; infinite bounds and the objective constant are
preserved. Only continuous variables are column-scaled, so integer and
binary domains are unchanged. Column scaling rejects quadratic and SOS
structures rather than silently modifying their linear parts.

Primal solutions and rays are recovered with \f$x = D z\f$. Row duals
and row Farkas multipliers are recovered with
\f$\pi = R^\top \widetilde\pi\f$, and reduced costs with
\f$r = D^{-1} \widetilde r\f$. An original-coordinate cut
\f$a^\top x \le b\f$ becomes \f$a^\top D z \le b\f$ in working
coordinates.

\section lib_milp_bnb_presolve_fixing Variable Fixing

`VariableFixing` substitutes the fixed value into every linear row and
into the objective constant, then removes the fixed variable from the
working model. Postsolve restores its value. Original-coordinate cuts
are translated by substituting the fixed value into their
right-hand side; a submitted point that disagrees with the fixed value
is rejected. Quadratic and SOS models are rejected. A reduced cost for
an eliminated variable is not available and throws; row duals and
certificates remain in the unchanged row coordinates.

\section lib_milp_bnb_presolve_protection Per-Presolver Protection

Protection is configured independently on each presolver with
`Annotation<bool>` objects whose default value is `false`.

```cpp
Annotation<bool> protected_variables(env,   "protected variables",   false);
Annotation<bool> protected_constraints(env, "protected constraints", false);

x.set(protected_variables,       true);
capacity.set(protected_constraints, true);

auto scaling = Presolvers::StandardScaling()
    .with_column_scaling(true)
    .with_protected_variables(protected_variables)
    .with_protected_constraints(protected_constraints);
```

Protection semantics are defined by each presolver. In
`StandardScaling`, a protected variable is not column-scaled; a
protected row is not row-scaled, and every variable with a nonzero
coefficient in such a row is also excluded from column scaling —
protecting only a variable does not prevent its incident rows from
being row-scaled. `VariableFixing` preserves protected variables.
`BoundRounding` and `OneRowBoundTightening` preserve protected
variables; the latter can also skip protected constraints. Constraint
protection in these presolvers applies to linear constraints only; it
does not advertise protection semantics for quadratic or SOS
constraints.

\section lib_milp_bnb_presolve_coordinates Original and Working Coordinates

The branch-and-bound engine maintains a separate presolved model and
an ordered history of the transformations actually applied, including
interleaved repeated passes. Forward translations follow that order;
postsolve traverses it in reverse. Public `Model` solution access and
the generic `Callback` primal point use original coordinates. Generic
callback cuts, lazy constraints, and submitted incumbents are
translated to working coordinates. The branch-and-bound-specific
callback interface, including `relaxation()` and `node()`, exposes
the working relaxation and its node state. An incumbent recovered from
the working model is checked against the original bounds,
integrality, and rows before being published.

\section lib_milp_bnb_presolve_info Typed Presolve Information

Presolvers may attach model-specific typed information without any
central registry change.

```cpp
if (model.has_presolve_info<Presolvers::StandardScaling>()) {
    const auto&  info          = model.presolve_info<Presolvers::StandardScaling>();
    const double column_factor = info.get_column_scale(x);         // D_jj
    const double row_divisor   = info.get_row_scale(capacity);     // 1 / R_ii
}
```

A missing entry is detected with `has_presolve_info`; direct
retrieval then throws. A missing scale entry means identity
(\f$D_{jj} = 1\f$ or \f$R_{ii} = 1\f$) for objects in the relevant
ancestor coordinate space. Copies and explicitly derived models in the
same `Env` share immutable information. Only a presolver can publish
mutable construction data, and no mutable alias is retained after
publication. A user-defined `Info` type must follow the same
immutability and lifetime contract. New variables or rows do not
acquire historical factors automatically.

\section lib_milp_bnb_presolve_custom_pricing Custom Pricing after Presolve

A Dantzig–Wolfe pricing model inherits the ancestor's typed metadata
generically; the decomposition itself does not interpret it. A
specialized `LambdaOptimizer` must use the *current* pricing objective
and return a point in the pricing model's coordinates. With
\f$x = D z\f$,

\f[
    c_{\mathrm{pricing},\,x} = D^{-1}\,c_{\mathrm{pricing},\,z},
    \qquad
    z = D^{-1}\,x.
\f]

For a historically scaled row,
\f$A_{ij} = \widetilde A_{ij} / (R_{ii} D_{jj})\f$ and
\f$b_i = \widetilde b_i / R_{ii}\f$, provided no later structural
transformation changed that row. Scaling metadata is not a complete
inverse for arbitrary reductions: the pricer must still respect current
branching bounds, added pricing rows, and its current objective
constant. Protecting domain-specific variables or rows is often
simpler.

The complete \ref example_mixed_integer_presolve_bap demonstrates a
presolve-aware custom pricer. Its `LambdaOptimizer` reads the current
pricing model, uses `StandardScaling::Info` to reconstruct that pricing
problem in original coordinates, solves it with CPLEX, and maps the
solution back to the scaled coordinates expected by column generation.
The toy production model has objective \f$-16\f$ at
\f$\mathrm{production} = 2\f$.

\page lib_milp_bnb_node_type Custom Node Types
\brief Attach algorithmic metadata to every branch-and-bound node.

\tableofcontents

The template parameter `NodeInfoT` of `BranchAndBound<NodeInfoT>` is
algorithmic metadata attached to every `Node<NodeInfoT>`. It does not
by itself add a variable or constraint to the mathematical model, nor
does storing data in it change a node relaxation. The default,
`DefaultNodeInfo`, records the result of solving a node: status and
termination reason, primal relaxation point, objective and bound, sum
of integrality infeasibilities, and the variable and constraint
branching decisions used by `DefaultNodeUpdator` to reconstruct that
node's relaxation.

A template parameter lets an advanced algorithm preserve additional
per-node state — for instance, information needed by a specialized
branching rule or node updator — while reusing the branch-and-bound
engine. A custom type is most conveniently derived from
`DefaultNodeInfo`. It must be default-constructible unless a root
instance is supplied through `with_root_node_info`, and it must
provide `clone()`, `create_child()`, and the static
`create_updator(const Model&, Model&)` function expected by the
optimizer. The methods consumed by the chosen branching, selection,
logging, and callback components must remain available. Deriving from
`DefaultNodeInfo` preserves the interface required by the standard
components.

```cpp
class MyNodeInfo : public DefaultNodeInfo {
    unsigned int m_tag = 0;
public:
    MyNodeInfo() = default;

    MyNodeInfo* clone() const override {
        return new MyNodeInfo(*this);
    }

    MyNodeInfo* create_child() const override {
        auto* result = new MyNodeInfo();
        result->m_tag = m_tag;
        return result;
    }

    static DefaultNodeUpdator<MyNodeInfo>* create_updator(
        const Model& source,
        Model&       relaxation
    ) {
        return new DefaultNodeUpdator<MyNodeInfo>(source, relaxation);
    }
};
```

Every node-dependent factory must use the same type.

```cpp
auto branch_and_bound = BranchAndBound<MyNodeInfo>()
    .with_node_optimizer(Gurobi::ContinuousRelaxation())
    .with_node_selection_rule(BestBound())
    .with_branching_rule(MostInfeasible());
```

Override `save` when extra data must be extracted from the solved
relaxation, and provide a custom `NodeUpdator<MyNodeInfo>` when
preparing and clearing a node requires more than applying the default
branching decisions. `NodeWithCGInfo` is an existing example: it
extends `DefaultNodeInfo` to save active column-generation columns
while continuing to use `DefaultNodeUpdator`.

\page lib_milp_bnb_strategy_comparison Strategy Comparison
\brief Qualitative comparison of the main node-selection and branching rules.

\tableofcontents

The choice of node-selection rule and branching rule governs how
quickly the algorithm finds a first incumbent and how quickly it
proves optimality.

\section lib_milp_bnb_strategy_comparison_node Node Selection

| Rule | Bound improvement | First incumbent | Memory | When to prefer |
|:-----|:------------------|:----------------|:-------|:---------------|
| **BestBound**    | Fastest  | Often late | High     | Proving optimality quickly.                   |
| **DepthFirst**   | Slow     | Very fast  | Low      | Reaching a first feasible point.              |
| **BestEstimate** | Balanced | Moderate   | Moderate | General-purpose default.                      |
| **BreadthFirst** | Slow     | Late       | Very high | Rarely; mainly for analysis.                  |

The node count is the number of LP relaxations solved, including the
root. A small node count does not always imply a small wall time —
expensive but informative nodes (strong branching) can be preferable
to many cheap nodes (depth-first + first infeasible). On the running
example, `BestBound + MostInfeasible` closes the gap in roughly five
nodes; `DepthFirst + FirstInfeasibleFound` reaches an incumbent faster
but explores more nodes before certifying optimality.

\section lib_milp_bnb_strategy_comparison_branching Branching Rule

| Rule                     | Nodes     | Per-node cost        | When to prefer |
|:-------------------------|:----------|:---------------------|:---------------|
| **MostInfeasible**       | Moderate  | Cheap                | Robust default. |
| **PseudoCost**           | Fewer     | Cheap after warm-up  | Long runs where history pays off. |
| **StrongBranching**      | Fewest    | Expensive            | Small trees where per-node cost is acceptable. |
| **FirstInfeasibleFound** | Most      | Cheapest             | Baseline comparisons.                           |

No single combination dominates every instance; enabling `with_logs`
exposes the gap trajectory, which should drive the choice on a given
problem family.

\section lib_milp_bnb_strategy_comparison_configure Configuring the Example

```cpp
// Fast first incumbent.
model.use(
    BranchAndBound()
        .with_node_optimizer(HiGHS::ContinuousRelaxation())
        .with_node_selection_rule(DepthFirst())
        .with_branching_rule(MostInfeasible())
);

// Aggressive bound improvement.
model.use(
    BranchAndBound()
        .with_node_optimizer(HiGHS::ContinuousRelaxation())
        .with_node_selection_rule(BestBound())
        .with_branching_rule(PseudoCost())
);
```

\page lib_milp_bnb_options Other Options
\brief Node evaluation, plunging, root checkpoint, solution pool, subtree exploration, parallel exploration, and logging.

\tableofcontents

In addition to the three required ingredients, the `BranchAndBound`
factory exposes several algorithmic options that control when and how
node relaxations are solved, how the search looks for a first
incumbent, and how the root relaxation is instrumented.

General optimizer parameters — time limits, optimality gaps,
tolerances, the `with_logs` switch — come from
`OptimizerFactoryWithDefaultParameters` and follow the usual
`with_*` convention.

\section lib_milp_bnb_options_node_evaluation Node Evaluation

The *node-evaluation mode* controls when a child node's LP relaxation
is solved. Two modes are supported, selected via `with_node_evaluation`.

- `NodeEvaluation::Eager` (default) solves every child relaxation
  immediately after the child is created. The node is inserted into
  the active set with its own LP bound.
- `NodeEvaluation::OnSelection` defers the relaxation solve until the
  node is actually selected by the node-selection rule. In the
  meantime, the child inherits its parent's certified lower bound.
  An optional *probe* of up to `t_probe_iterations` iterations of the
  node optimizer is run at creation time; the probe can tighten the
  inherited bound and supply a selection score.

```cpp
branch_and_bound.with_node_evaluation(NodeEvaluation::OnSelection, 10);
```

Deferred evaluation reduces the number of LP solves on pruned subtrees
when the node-selection rule processes the active set lazily, but it
weakens the lower bound available at insertion and is therefore most
useful with inexpensive or warm-started relaxations. Deferred
evaluation does not currently compose with `with_subtree_depth`; the
combination throws at `build` time.

\section lib_milp_bnb_options_plunging Plunging

A *plunge* is a bounded depth-first exploration launched immediately
after the root relaxation, used to secure a first incumbent when the
registered callbacks did not submit one. Plunging is disabled by
default.

```cpp
branch_and_bound
    .with_plunging(true)
    .with_plunging_node_limit(50)
    .with_plunging_branching_rule(MostInfeasible());
```

`with_plunging_node_limit` bounds the number of non-root nodes
evaluated during the plunge. `with_plunging_branching_rule` selects a
branching rule for the plunge only; when omitted, the plunge reuses
the main branching rule.

\section lib_milp_bnb_options_root_checkpoint Root Checkpoint

A *root checkpoint* runs the root relaxation with temporary resource
limits, invokes the registered callbacks on the resulting point, and
then re-solves the root relaxation with the original limits. The
mechanism exposes an early root snapshot to callbacks — for instance,
to let a cut generator strengthen the formulation before the root is
fully solved.

```cpp
branch_and_bound.with_root_checkpoint(/* iteration limit */ 100,
                                      /*  time limit, s  */ 1.0);
```

A previously configured checkpoint is cleared with
`without_root_checkpoint`.

\section lib_milp_bnb_options_solution_pool Solution Pool Size

The runtime optimizer currently stores up to ten incumbents
internally and exposes them through the standard `Model` solution-pool
interface (`get_n_solutions`, `set_solution_index`). The value ten is
an implementation default; the `BranchAndBound` factory does not
expose a public setter for it.

\section lib_milp_bnb_options_sub_tree Subtree Exploration

`with_subtree_depth(depth)` controls how far each selected child's
subtree is explored before the remaining active nodes are merged back
into the main search. The default depth is zero: each child root is
solved before control returns to the main node-selection rule. A
depth of one explores one further branching level, and so on.

```cpp
branch_and_bound.with_subtree_depth(1);
```

\section lib_milp_bnb_options_parallel Parallel Exploration

`with_n_threads(n)` explores the tree with `n` threads after the root
node. Each thread has its own copy of the relaxation. It repeatedly
takes an active node, chosen by the node-selection rule, creates its
child nodes and explores their subtrees, to the depth given by
`with_subtree_depth`, while the other threads do the same with other
nodes. Until its subtrees are back among the active nodes, the bound
of a node in progress takes part in the lower bound. The exploration
is not deterministic: the order of the nodes, hence the node count and
the incumbent among several optimal solutions, may change from one run
to the next.

```cpp
branch_and_bound.with_n_threads(4);
```

idol code runs in one thread at a time: the threads work in parallel
while the CPLEX, Gurobi or SCIP optimizers of their relaxations solve.
HiGHS and Osi keep their solves sequential, so they get no speedup.
GLPK cannot be used: it keeps its memory per thread, and its optimizers
throw an exception when the threads of the branch-and-bound use them.
The callbacks and branching rules keep a state shared by the threads,
so one thread at a time runs them, even when they solve models, as
strong branching does. The thread limit of the branch-and-bound is
divided among the node solves. Deferred node evaluation does not
support several threads.

The cuts are shared by the threads. A lazy cut enters every relaxation
before its next solve. A user cut, valid in every node, enters the cut
pools of the other relaxations, which add it to their relaxation when
their solution violates it, as for the cuts of their own pool.

Relaxation optimizers that implement `SharesInformation` exchange
items that stay valid for the other threads through a
`SharedInformation`:

- the Dantzig-Wolfe decomposition, e.g., in a branch-and-price, shares
  the points and rays generated by its pricing problems. Those of the
  other threads enter the column pool of the sub-problem with the same
  variables; a column of the pool enters the master when it is
  feasible for the sub-problem of the node and improves the master;
- the Lagrangian cut generation and the Dantzig-Wolfe max-min optimizer
  of the bilevel-based branch-and-bound share the scenarios they
  generate. Those of the other threads give cuts in the nodes whose
  bounds contain them. These node optimizers are built on the bounds of
  the root node, so that the values they derive from them, e.g., their
  big-M values, are valid in every node.

\section lib_milp_bnb_options_logs Logging

`with_logs(true)` enables logging. Unless another logger is attached,
`BranchAndBound` uses `Logs::BranchAndBound::Info`, which prints the
root relaxation and periodic progress; the default interval is five
seconds, and node-optimizer logs are disabled after the root. The
logger is configured explicitly with `with_logger`;
`with_frequency_in_seconds` changes the progress interval, and
`with_node_logs(true)` keeps the node optimizer's logs enabled past
the root.

```cpp
branch_and_bound
    .with_logs(true)
    .with_logger(
        Logs::BranchAndBound::Info()
            .with_frequency_in_seconds(1)
            .with_node_logs(false)
    );
```

Each of `with_node_optimizer`, `with_branching_rule`,
`with_node_selection_rule`, `with_logger`, and `with_root_node_info`
may be configured only once. In contrast, `add_callback` and
`add_presolver` may be called repeatedly to compose several callbacks
or presolve operations.
