\page lib_milp_branch_and_price Branch-and-Price
\brief Solve a decomposable MILP with Dantzig-Wolfe column generation inside branch-and-bound.

\tableofcontents

The purpose of this page is to solve a mixed-integer linear program by
branch-and-price with idol: Dantzig-Wolfe column generation at every
node of a branch-and-bound tree.
It introduces the decomposition annotation, the recommended preset
`Presets::BranchAndPrice`, and the explicit `BranchAndBound + DantzigWolfeDecomposition`
composition used when the preset is not flexible enough.

Branch-and-bound itself is covered in \ref lib_milp_branch_and_bound;
the modeling primitives in \ref lib_milp_modeling.

\section lib_milp_bap_problem A Decomposable MILP

Consider the generalized assignment problem (GAP): \f$|J|\f$ jobs must
be assigned to \f$|I|\f$ machines so as to minimize the total cost,
subject to per-machine capacity constraints.

\f[
\begin{aligned}
\min_{x}\quad & \sum_{i\in I}\sum_{j\in J} c_{ij}\, x_{ij} \\
\text{s.t.}\quad & \sum_{j\in J} r_{ij}\, x_{ij} \le C_i, && i \in I, \\
                 & \sum_{i\in I} x_{ij} = 1,              && j \in J, \\
                 & x_{ij} \in \{0,1\},                    && i \in I,\; j \in J.
\end{aligned}
\f]

The capacity constraints involve only the variables of one machine
each, while the assignment constraints link all machines. This
*block-angular* structure is exactly the one exploited by Dantzig-Wolfe:
the capacity constraints become \f$|I|\f$ independent knapsack
subproblems, and the assignment constraints form the master.

We use a small instance with \f$|I|=2\f$ machines and \f$|J|=3\f$ jobs.

| | Resource \f$r_{ij}\f$ | | | Cost \f$c_{ij}\f$ | | |
|:-:|:-:|:-:|:-:|:-:|:-:|:-:|
|            | \f$j{=}0\f$ | \f$j{=}1\f$ | \f$j{=}2\f$ | \f$j{=}0\f$ | \f$j{=}1\f$ | \f$j{=}2\f$ |
| \f$i{=}0\f$ | 5 | 3 | 2 | 8 | 4 | 5 |
| \f$i{=}1\f$ | 4 | 2 | 3 | 7 | 6 | 3 |

with capacity \f$C_0 = C_1 = 6\f$. The unique optimal assignment is
\f$(x_{02}, x_{11}, x_{10}) = 1\f$ with cost \f$16\f$.

\section lib_milp_bap_program The idol Program

The following program declares the model, attaches
`Presets::BranchAndPrice`, and prints the solution.

```cpp
#include <iostream>
#include <vector>
#include "idol/modeling.h"
#include "idol/mixed-integer/optimizers/presets/BranchAndPrice.h"
#include "idol/mixed-integer/optimizers/wrappers/HiGHS/HiGHS.h"

using namespace idol;

int main() {
    const std::vector<std::vector<double>> c = { { 8, 4, 5 }, { 7, 6, 3 } };
    const std::vector<std::vector<double>> r = { { 5, 3, 2 }, { 4, 2, 3 } };
    const std::vector<double>              C = { 6, 6 };

    const unsigned int m = C.size();
    const unsigned int n = c[0].size();

    Env env;
    Model model(env);

    auto x = model.add_vars(Dim<2>(m, n), 0, 1, Binary, 0, "x");

    std::vector<Ctr> capacity;
    capacity.reserve(m);
    for (unsigned int i = 0; i < m; ++i) {
        capacity.push_back(model.add_ctr(
            idol_Sum(j, Range(n), r[i][j] * x[i][j]) <= C[i]));
    }

    for (unsigned int j = 0; j < n; ++j) {
        model.add_ctr(idol_Sum(i, Range(m), x[i][j]) == 1);
    }

    model.set_obj_expr(idol_Sum(i, Range(m),
        idol_Sum(j, Range(n), c[i][j] * x[i][j])));

    Annotation<unsigned int> decomposition(env, "decomposition", MasterId);
    for (unsigned int i = 0; i < m; ++i) {
        capacity[i].set(decomposition, i);
    }

    model.use(Presets::BranchAndPrice(
        decomposition,
        HiGHS::ContinuousRelaxation(),
        HiGHS()));
    model.optimize();

    std::cout << "Status:    " << model.get_status()   << '\n'
              << "Objective: " << model.get_best_obj() << '\n';
    return 0;
}
```

The program prints

```
Status:    Optimal
Objective: 16
```

The remaining paragraphs walk through the decomposition annotation,
the preset, and the alternative explicit composition.

\subsection lib_milp_bap_annotation Annotating the decomposition

idol learns the block structure from an `Annotation<unsigned int>` on
the constraints (see \ref lib_milp_modeling_annotations). The
convention is to leave master constraints at the default
`MasterId` and label each subproblem constraint with its zero-based
subproblem identifier:

```cpp
Annotation<unsigned int> decomposition(env, "decomposition", MasterId);

for (unsigned int i = 0; i < m; ++i) {
    capacity[i].set(decomposition, i);         // subproblem i
}
// Assignment constraints are left at the default, i.e. in the master.
```

Variables are inferred from the constraints: a variable that appears
only in the rows of subproblem \f$i\f$ is placed in that subproblem; a
variable that appears in more than one subproblem is rejected (idol
does not support linking variables). A constraint whose annotation is
`MasterId` stays in the master.

\subsection lib_milp_bap_preset The recommended preset

`Presets::BranchAndPrice(decomposition, master_optimizer, pricing_optimizer)`
returns a `BranchAndBound<NodeWithCGInfo>` factory with a configuration
that works well across standard instances:

- `MostInfeasible` branching on the original variables, `BestBound`
  node selection;
- Dantzig-Wolfe column generation with adaptive dual-price smoothing
  (Wentges rule);
- `OneRowBoundTightening` followed by `StandardScaling` presolve;
- `IntegerMaster` primal heuristic;
- `CglCutCallback` when idol is linked with Cgl;
- a root checkpoint that runs column generation for a bounded time
  before firing the standard callbacks.

The caller supplies two optimizer factories — a *master optimizer*,
which solves the restricted master LP, and a *pricing optimizer*,
which solves each subproblem as a MILP. The master optimizer must be
a continuous-relaxation factory (such as `HiGHS::ContinuousRelaxation()`
or `GLPK::ContinuousRelaxation()`); the pricing optimizer is a full
MILP solver.

The returned factory can still be configured through the normal
`BranchAndBound` interface:

```cpp
auto algorithm = Presets::BranchAndPrice(
    decomposition, HiGHS::ContinuousRelaxation(), HiGHS());

algorithm.with_time_limit(300).with_logs(false);
model.use(algorithm);
```

Call `without_root_checkpoint()` on the returned factory to disable
the root checkpoint.

\subsection lib_milp_bap_explicit Explicit composition

When a non-preset stabilization, a different infeasibility strategy,
or a per-subproblem optimizer is required, compose
`BranchAndBound<NodeWithCGInfo>` and `DantzigWolfeDecomposition`
directly with `operator+`.

```cpp
#include "idol/mixed-integer/optimizers/branch-and-bound/BranchAndBound.h"
#include "idol/mixed-integer/optimizers/branch-and-bound/nodes/NodeWithCGInfo.h"
#include "idol/mixed-integer/optimizers/branch-and-bound/branching-rules/factories/MostInfeasible.h"
#include "idol/mixed-integer/optimizers/branch-and-bound/node-selection-rules/factories/BestBound.h"
#include "idol/mixed-integer/optimizers/dantzig-wolfe/DantzigWolfeDecomposition.h"
#include "idol/mixed-integer/optimizers/dantzig-wolfe/SubProblem.h"

const auto column_generation = DantzigWolfeDecomposition(decomposition)
    .with_master_optimizer(HiGHS::ContinuousRelaxation())
    .with_default_sub_problem_spec(
        DantzigWolfe::SubProblem().add_optimizer(HiGHS()));

const auto branch_and_bound = BranchAndBound<NodeWithCGInfo>()
    .with_branching_rule(MostInfeasible())
    .with_node_selection_rule(BestBound());

model.use(branch_and_bound + column_generation);
model.optimize();
```

The `NodeWithCGInfo` node type is required because column-generation
state (active columns, dual values, stabilization data) must be
preserved across sibling nodes.

\subsection lib_milp_bap_results Reading the result

Status, objective, best bound, and primal values are queried on the
model exactly as for any other optimizer:

```cpp
std::cout << "Objective:  " << model.get_best_obj()   << '\n';
std::cout << "Best bound: " << model.get_best_bound() << '\n';
for (unsigned int i = 0; i < m; ++i) {
    for (unsigned int j = 0; j < n; ++j) {
        if (model.get_var_primal(x[i][j]) > 0.5) {
            std::cout << "x[" << i << "][" << j << "] = 1\n";
        }
    }
}
```

Primal values are reported in the *original* coordinates
\f$x_{ij}\f$ of the deterministic formulation, not on the master
columns.

\section lib_milp_bap_striplib Reading a strIPlib Decomposition

[strIPlib](https://striplib.or.rwth-aachen.de/) distributes
mixed-integer models together with decompositions in GCG's `.dec`
format. `DantzigWolfe::read_from_striplib` reads a model file and its
`.dec` file and returns a model together with the decomposition
annotation:

```cpp
#include "idol/mixed-integer/optimizers/dantzig-wolfe/DantzigWolfeDecomposition.h"

Env env;
auto [model, decomposition] = DantzigWolfe::read_from_striplib(
    env, "instance.lp", "instance.dec");

model.use(Presets::BranchAndPrice(
    decomposition, HiGHS::ContinuousRelaxation(), HiGHS()));
model.optimize();
```

The model file is read through `Model::read_from_file`, so an
installed solver wrapper capable of importing its format must be
available. Compressed files from a strIPlib archive must be extracted
first.

Constraints declared under `MASTERCONSS` stay in the master.
Constraints declared under `BLOCK`, `BLOCKCONS`, or `BLOCKCONSS` are
mapped to zero-based idol subproblem identifiers, even though GCG
block numbers start at one. `BLOCKVARS` and `MASTERVARS` declarations
are honored. Variables are inferred from block constraints otherwise.

idol rejects presolved decompositions, empty blocks, nonlinear
models, and linking variables that occur in more than one block;
unknown names, duplicate assignments, malformed sections, and
unassigned constraints with `CONSDEFAULTMASTER = 0` all raise an
exception.

Cite the instance's original source as indicated by strIPlib and the
library itself: M. Bastubbe, A. Helber, L. Kirchhart, M. Lübbecke,
N. Rieken, and J. Witt, *strIPlib: Structured Integer Programming
Library*, https://striplib.or.rwth-aachen.de/.

\section lib_milp_bap_next Next Steps

Several topics are not yet covered on dedicated sub-pages. The most
useful entry points right now are:

- \ref lib_milp_bnb_presolve_custom_pricing — writing a custom pricer
  with `LambdaOptimizer` that remains correct after presolve rescales
  the model.
- The example \ref example_mixed_integer_presolve_bap — a complete
  presolve-aware custom pricer.
- The example \ref example_mixed_integer_gap_bap — the running
  example of this page, with a few more configuration knobs enabled.
