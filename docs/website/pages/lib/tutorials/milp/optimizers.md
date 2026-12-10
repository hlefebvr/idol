\page lib_milp_optimizers Optimizers and Solutions
\brief Configure optimizers, read results, re-solve after model changes, compose algorithms, and implement a custom optimizer.

\tableofcontents

Formulating a `Model` and solving it are separate concerns in idol. A
model stores variables, constraints, and an objective function, but it can
only be solved once an optimizer has been attached. This page covers the
optimizer interface — configuration, result access, re-optimization,
algorithmic composition, and the extension points used to implement a new
optimizer.

The content splits into two layers.

- *Factories* are reusable configuration objects of type
  `OptimizerFactory`. They encode the choice of solver or algorithm, its
  parameters, and — for algorithmic factories — subordinate optimizer
  factories.
- *Optimizers* are runtime objects of type `Optimizer` bound to one
  `Model`. They synchronize the model with a solver, perform the solve,
  and expose the status and solution interface.

Users normally configure factories and let `Model` own the created
optimizer.

\section lib_milp_optimizers_lifecycle Lifecycle

The usual sequence is: construct a model, configure a factory, attach the
factory with `Model::use`, and call `Model::optimize`.

```cpp
#include "idol/modeling.h"
#include "idol/mixed-integer/optimizers/wrappers/HiGHS/HiGHS.h"

using namespace idol;

Env env;
Model model(env);

const auto x = model.add_var(0, Inf, Continuous, -1, "x");
model.add_ctr(x <= 4);

auto highs = HiGHS();
highs.with_time_limit(60).with_logs(true);

model.use(highs);
model.optimize();
```

`Model::use(factory)` asks the factory to construct an optimizer for the
model, stores it, and clones the factory into the model so that the
original `highs` variable does not need to outlive the model. The call
`Model::optimize` synchronizes pending updates with the attached
optimizer and invokes its solve routine.

Calling `optimize` without an attached optimizer throws an exception. The
companion methods

```cpp
model.has_optimizer();     // true if an optimizer is attached
model.unuse();             // detach the optimizer and the stored factory
model.use(another);        // replace the currently attached optimizer
```

cover the rest of the lifecycle.

\section lib_milp_optimizers_config Configuring Factories

Every factory derived from `OptimizerFactoryWithDefaultParameters<Factory>`
provides a fluent interface for common parameters,

```cpp
auto optimizer = HiGHS()
    .with_time_limit(300)
    .with_thread_limit(4)
    .with_tol_mip_relative_gap(1e-4)
    .with_presolve(true)
    .with_logs(true);

model.use(optimizer);
```

Values explicitly set on the factory take precedence over the defaults
stored in the environment. A factory may also accept its own
solver-specific options; an optimizer may reject an unsupported option at
`create` time rather than silently ignoring it.

\section lib_milp_optimizers_results Querying Results

The model forwards the common result interface to its attached optimizer.
What is available depends on the status, the reason, and the capabilities
of the optimizer. The status should always be checked before result
values are read.

\subsection lib_milp_optimizers_results_primal Primal values

Primal variable values are available when `status == Optimal` or
`status == Feasible`.

```cpp
model.optimize();

if (model.get_status() == Optimal || model.get_status() == Feasible) {
    for (const auto& var : model.vars()) {
        std::cout << var.name() << " = "
                  << model.get_var_primal(var) << '\n';
    }
    std::cout << "Objective: " << model.get_best_obj()   << '\n'
              << "Bound:     " << model.get_best_bound() << '\n';
}
```

`Model::get_best_obj` returns the objective value of the best known
feasible point; `Model::get_best_bound` returns the optimizer's valid
bound on the optimal value. In a proven optimum, the two coincide.

\subsection lib_milp_optimizers_results_dual Dual values and reduced costs

Dual multipliers and reduced costs are produced by LP solvers for
continuous models, and by MIP solvers for the continuous relaxation only.
They are therefore typically available when `status == Optimal` and the
model contains only continuous variables.

```cpp
const double dual = model.get_ctr_dual(c);          // shadow price of c
const double rc   = model.get_var_reduced_cost(x);  // reduced cost of x
```

A MIP optimizer usually does not expose duals after solving the integer
program; it may expose them after solving the root relaxation. The
individual optimizer interface documents the specific availability.

\subsection lib_milp_optimizers_results_ray Primal rays

An unbounded linear program admits a direction of unbounded improvement.
When `status == Unbounded`, idol exposes such a direction through
`get_var_ray`,

```cpp
if (model.get_status() == Unbounded) {
    for (const auto& var : model.vars()) {
        std::cout << var.name() << " ray = "
                  << model.get_var_ray(var) << '\n';
    }
}
```

The ray is a vector \f$d\f$ such that, for every feasible \f$x\f$ and
every \f$\lambda \ge 0\f$, the point \f$x + \lambda d\f$ is feasible and
has objective value tending to \f$-\infty\f$.

\subsection lib_milp_optimizers_results_farkas Farkas certificates

An infeasible linear program admits a Farkas certificate — a vector of
dual multipliers \f$y\f$ witnessing infeasibility. idol exposes it
through `get_ctr_farkas` when `status == Infeasible` and
`reason == Proved`,

```cpp
if (model.get_status() == Infeasible && model.get_reason() == Proved) {
    for (const auto& ctr : model.ctrs()) {
        std::cout << ctr.name() << " Farkas = "
                  << model.get_ctr_farkas(ctr) << '\n';
    }
}
```

A certificate is not guaranteed even when the solver proves
infeasibility. Where the solver supports it, the detailed infeasibility
information can be enabled on the factory with
`.with_infeasible_or_unbounded_info(true)`.

\subsection lib_milp_optimizers_results_pool Solution pool

Some branch-and-bound solvers retain multiple feasible solutions found
during search. The pool is indexed from zero, index zero being the
incumbent,

```cpp
const unsigned int n = model.get_n_solutions();

for (unsigned int i = 0; i < n; ++i) {
    model.set_solution_index(i);
    std::cout << "Solution " << i
              << ": obj = " << model.get_best_obj() << '\n';
}

model.set_solution_index(0); // reset to the incumbent
```

Pool support is optimizer-specific. When only the incumbent is retained,
`get_n_solutions` returns `1` and `set_solution_index(0)` is a no-op.

\section lib_milp_optimizers_reoptimize Modifying and Re-solving

An optimizer stays bound to its model across successive calls to
`Model::optimize`. Modifications applied to the model are forwarded to
the optimizer and, when possible, resolved incrementally rather than
triggering a full rebuild. The forwarded modifications are

- variable bounds (`set_var_lb`, `set_var_ub`),
- variable type (`set_var_type`),
- objective coefficients and constant (`set_var_obj`, `set_obj_const`,
  `set_obj_expr`),
- constraint right-hand side (`set_ctr_rhs`),
- constraint sense (`set_ctr_type`),
- single matrix coefficients and complete rows (`set_mat_coeff`,
  `set_ctr_row`),
- additions and removals of variables and constraints.

If a modification is unsupported by the attached optimizer, an exception
is thrown; the model is not silently left inconsistent.

\subsection lib_milp_optimizers_reoptimize_example Example

The following program solves the same LP twice, tightening an upper
bound between solves.

```cpp
#include "idol/modeling.h"
#include "idol/mixed-integer/optimizers/wrappers/HiGHS/HiGHS.h"
using namespace idol;

Env env;
Model model(env);

const auto x = model.add_var(0, 10, Continuous, -1, "x");
model.add_ctr(x <= 8);

model.use(HiGHS());

model.optimize();
std::cout << "First solve: x = " << model.get_var_primal(x) << '\n';

model.set_var_ub(x, 5);
model.optimize();
std::cout << "Second solve: x = " << model.get_var_primal(x) << '\n';
```

The optimizer applies the updated bound before the second solve. The
underlying problem representation is not rebuilt.

\subsection lib_milp_optimizers_reoptimize_add Adding and removing objects

Variables and constraints can be added or removed between solves. The
optimizer adjusts its internal representation accordingly.

```cpp
const auto cut = model.add_ctr(x <= 3);
model.optimize();
std::cout << "With cut: x = " << model.get_var_primal(x) << '\n';

model.remove(cut);
model.optimize();
std::cout << "After removal: x = " << model.get_var_primal(x) << '\n';
```

\subsection lib_milp_optimizers_reoptimize_switch Switching optimizers

Calling `Model::use` with a new factory replaces the attached optimizer.
The new optimizer is built from scratch; previous warm-start data is
not transferred. This is the appropriate operation when switching
between solvers, or between a continuous relaxation and the integer
program,

```cpp
model.use(HiGHS());
model.optimize();

model.use(Gurobi());
model.optimize();
```

\section lib_milp_optimizers_access Accessing the Runtime Optimizer

For algorithms that interact with the optimizer beyond the common
interface — for instance, a branch-and-bound that reads node-specific
information — the model exposes the runtime object through
`Model::optimizer()`. The returned type is `Optimizer&`.

```cpp
#include "idol/mixed-integer/optimizers/wrappers/HiGHS/Optimizers_HiGHS.h"

if (model.optimizer().is<Optimizers::HiGHS>()) {
    const auto& highs = model.optimizer().as<Optimizers::HiGHS>();
    std::cout << "Optimizer: " << highs.name() << '\n';
}
```

Note that the runtime type is `Optimizers::HiGHS`, while the factory type
is `HiGHS`. The methods `is<T>` and `as<T>` test and return the concrete
runtime type, respectively; a mismatched cast throws. In most situations,
the `Model`-level methods suffice and the runtime optimizer need not be
accessed directly.

\section lib_milp_optimizers_composition Composing Algorithms

Algorithmic factories accept other factories for the optimizers of their
subproblems. The choice of subordinate solver is therefore part of the
configuration, not hard-coded in the algorithm. The native
branch-and-bound factory is the canonical example,

```cpp
auto bnb = BranchAndBound<DefaultNodeInfo>()
    .with_node_optimizer(HiGHS::ContinuousRelaxation())
    .with_branching_rule(MostInfeasible())
    .with_node_selection_rule(BestBound())
    .with_time_limit(300);

model.use(bnb);
```

Each component remains a factory or strategy object until the owning
algorithm instantiates it. Composition is specific to the configuration
methods exposed by each algorithm; it does not imply that arbitrary
factories can be substituted through a universal interface.

\section lib_milp_optimizers_custom Writing a Custom Optimizer

A new optimizer is implemented by two cooperating classes: a public
factory derived from `OptimizerFactory`, and a model-bound runtime class
derived from `Optimizer` or one of its helpers. The factory holds
configuration; the runtime class executes the solve and reads the model
through `Optimizer::parent()`. This section documents the extension
points; translating idol objects to a particular solver is necessarily
backend-specific and falls outside the scope of this page.

\subsection lib_milp_optimizers_custom_factory The factory

A factory implements two operations.

- `create(const Model&) const` allocates and returns a new runtime
  optimizer bound to the supplied model.
- `clone() const` returns an independent copy of the factory, which
  `Model::use` stores alongside the runtime optimizer.

Most factories derive from `OptimizerFactoryWithDefaultParameters<Factory>`
rather than directly from `OptimizerFactory`. This CRTP helper supplies
the standard fluent setters (`with_time_limit`, `with_logs`, tolerance
configuration, …). A factory may add its own `with_*` methods for
options specific to its algorithm or wrapped solver.

The `HiGHS` factory is a minimal representative pattern: it stores the
continuous-relaxation option, builds an `Optimizers::HiGHS` from the model
and that option, and implements `clone` by copying itself. The base
`OptimizerFactory::operator()` subsequently applies factory-level values,
or environment defaults when none was set, to the newly created
optimizer.

A factory should own or clone the subordinate factories used by its
algorithm. References to temporary factories passed in `with_*`
configuration must never outlive the call site.

\subsection lib_milp_optimizers_custom_runtime The runtime optimizer

Every runtime optimizer is constructed from a `const Model&`, which is
forwarded to the `Optimizer` base constructor. The method
`Optimizer::parent()` then provides model-specific access to rows,
columns, bounds, objective coefficients, and object indices.

The virtual methods implemented by a concrete optimizer are grouped as
follows.

| Responsibility | Core virtual methods |
|----------------|----------------------|
| Initial construction | `build()` |
| Solve lifecycle      | `hook_optimize()` and, optionally, `hook_before_optimize()` and `hook_after_optimize()` |
| Object changes       | `add(...)`, `remove(...)`, and `update()` |
| Attribute changes    | `update_obj`, `update_rhs`, `update_obj_constant`, and the matrix/constraint/variable update methods |
| Common results       | `get_status`, `get_reason`, `get_best_obj`, `get_best_bound`, primal, dual, ray, Farkas, and gap methods |
| Solution pool        | `get_n_solutions`, `get_solution_index`, `set_solution_index` |
| Utilities            | `name()` and `write(...)` |

The overloads for adding and removing `Var`, `Ctr`, and `QCtr` are
mandatory. The base implementation of SOS add/remove throws an
unsupported-feature exception; override those methods only when SOS
support is actually provided. A result method or update path that is
unsupported must throw explicitly; it must not return invented data.

The method `Optimizer::optimize()` is final in the base class. It calls
`update()`, starts the timer, invokes the before/solve/after hooks, and
stops the timer. Concrete implementations place the actual solve in
`hook_optimize()` rather than overriding the whole lifecycle.

\subsection lib_milp_optimizers_custom_patterns Patterns

Two patterns are used throughout the existing codebase.

- **Solver wrappers.** A wrapper such as `Optimizers::HiGHS` derives from
  `OptimizerWithLazyUpdates`. It maps idol objects to solver-side handles,
  translates pending additions and changes in `hook_add` and
  `hook_update`, invokes the external solver in `hook_optimize`, and
  translates the solver's status and solution back to the common
  interface.
- **Algorithmic optimizers.** A native algorithm may derive from
  `Optimizer` directly, or from `Algorithm`, which already stores the
  common status, reason, best objective, and best bound and implements
  the gap computation. Such an optimizer typically constructs its own
  internal models and attaches subordinate optimizers to solve them. It
  must still define how modifications to its parent model affect its
  internal state.

\subsection lib_milp_optimizers_custom_lazy Lazy-update support

The helper template
`OptimizerWithLazyUpdates<VarImplT, CtrImplT, QCtrImplT, SOSCtrImplT>`
is used by wrappers that defer synchronization with the solver until
`update`, `optimize`, or `write` requires it. The template parameters
are the solver-side handle types corresponding to idol variables and
constraints.

A derived class overrides the hooks `hook_build`, `hook_add`,
`hook_update`, `hook_remove`, `hook_update_objective`, `hook_update_rhs`,
and `hook_update_matrix`. The helper tracks pending objects and exposes
`operator[]` for retrieving the solver-side handles associated with the
variables and linear constraints of the parent model.

Updates to an existing quadratic or SOS constraint are not supported by
the lazy-update path; they currently throw. A new optimizer should
document the object types and update operations it actually supports
rather than inheriting the base signature unchanged.

\subsection lib_milp_optimizers_custom_checklist Checklist

Before a new optimizer is exposed through its factory, its implementation
is expected to:

1. construct and clone the factory without lifetime leaks;
2. bind each runtime optimizer to exactly one parent model;
3. translate every supported model object and the minimization objective
   correctly;
4. handle additions, removals, and attribute changes consistently;
5. report unsupported quadratic or SOS features explicitly through
   `idol::Exception`;
6. map status, reason, bounds, solutions, rays, and certificates
   faithfully, without manufacturing unavailable values;
7. apply the common parameters and tolerances supported by the backend;
8. include tests for initial construction, re-optimization after each
   supported modification, result access, and unsupported operations.

Representative existing implementations are the `HiGHS` factory with
`Optimizers::HiGHS` for a solver integration, and `LambdaOptimizer` with
`Optimizers::LambdaOptimizer` for a small algorithmic optimizer built on
the `Algorithm` base class.
