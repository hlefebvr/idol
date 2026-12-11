\page lib_milp_modeling Modeling Reference
\brief Environments, models, variables, expressions, constraints, objectives, and annotations.

\tableofcontents

This page documents the modeling layer of idol.
The objects introduced here — `Env`, `Model`, `Var`, `LinExpr<T>`,
`AffExpr<T>`, `QuadExpr<T>`, `Ctr`, `QCtr`, `SOSCtr`, and
`Annotation<T>` — are the primitives used to describe every
optimization problem supported by the library.

The optimizer interface is covered separately in
\ref lib_milp_optimizers.

\section lib_milp_modeling_env The Optimization Environment

Every optimization object managed by idol belongs to an environment of
type `Env`. The environment acts both as an owner of the objects' storage
and as a registry of their model-specific versions.

\subsection lib_milp_modeling_env_role Role and lifetime

The environment serves two purposes.

- **Object ownership.** When an environment is destroyed, every object
  created within it is destroyed as well. Variables and constraints must
  therefore not be referenced after their environment has gone out of
  scope. In practice, a single environment is created at the top of
  `main` and outlives every model, variable, and constraint.
- **Version storage.** A given `Var` or `Ctr` may appear in several
  models with model-specific bounds, coefficients, types, or indices.
  These versions are stored in the environment and keyed by the model
  identifier. Mixing objects from different environments in the same
  model is undefined behavior.

Creating an environment is a single declaration,

```cpp
Env env;
```

after which models, variables, and constraints can be built within it.

\subsection lib_milp_modeling_env_defaults Default tolerances and parameters

The environment stores the default tolerances and parameters inherited by
optimizers created within it. These defaults can be overridden locally on
an optimizer factory (see \ref lib_milp_optimizers_config), but setting
them on the environment is often convenient when the same configuration
applies to every solve. The call

```cpp
env.set_tol_mip_relative_gap(1e-3);
```

changes the default relative gap used by every optimizer attached to a
model of `env`. Locally, the same change on a single optimizer reads

```cpp
auto glpk = GLPK();
glpk.with_tol_mip_relative_gap(1e-3);
model.use(glpk);
```

The exposed tolerances and parameters are the following.

| Tolerance | Role |
|-----------|------|
| `tol_mip_relative_gap` | Relative optimality gap |
| `tol_mip_absolute_gap` | Absolute optimality gap |
| `tol_integer`          | Integrality tolerance |
| `tol_feasibility`      | Feasibility tolerance |
| `tol_optimality`       | Reduced-cost test tolerance |

| Parameter | Role |
|-----------|------|
| `param_logs`                         | Enable or disable solver logs |
| `param_presolve`                     | Enable or disable presolve |
| `param_time_limit`                   | Wall-clock time limit (seconds) |
| `param_thread_limit`                 | Thread count limit |
| `param_best_bound_stop`              | Stop when the best bound is reached |
| `param_best_obj_stop`                | Stop when the best objective is reached |
| `param_iteration_limit`              | Iteration limit |
| `param_infeasible_or_unbounded_info` | Request detailed infeasibility information |

Each entry is read with `env.get_<name>()` and written with
`env.set_<name>(value)`.

\section lib_milp_modeling_model Models

A `Model` is the container for a set of variables, a set of constraints,
and an objective function. It is created from an environment,

```cpp
Env env;
Model model(env);
```

and extended by adding variables and constraints. Every model is
interpreted as a minimization problem; a maximization objective is
expressed by negating the objective expression. Since
\f$\max_{x \in X} f(x) = -\min_{x \in X} -f(x)\f$ holds unconditionally,
this is not a modeling restriction.

\subsection lib_milp_modeling_model_import Importing from a file

A model can also be built from an `.lp` or `.mps` file through an external
solver. For instance, with GLPK,

```cpp
Env env;
auto model = GLPK::read_from_file(env, "/path/to/some/file.mps");
```

If the file declares a maximization objective, the reader negates the
objective during import so that the resulting idol model remains a
minimization. Objective values reported by idol are then the negatives of
the values reported by the original file.

\subsection lib_milp_modeling_model_inspect Inspection

The methods `Model::vars()`, `Model::ctrs()`, `Model::qctrs()`, and
`Model::sosctrs()` iterate over the model's variables, linear
constraints, quadratic constraints, and SOS constraints. They expose a
standard forward range,

```cpp
for (const auto& var : model.vars()) {
    std::cout << var.name() << '\n';
}
std::cout << "N. vars        : " << model.vars().size()    << '\n'
          << "N. linear ctrs : " << model.ctrs().size()    << '\n'
          << "N. quad. ctrs  : " << model.qctrs().size()   << '\n'
          << "N. SOS ctrs    : " << model.sosctrs().size() << '\n';
```

Model-specific attributes of an object are read through methods of the
form `model.get_<object>_<attribute>(obj)`, where `<object>` is one of
`var`, `ctr`, `qctr`, `sosctr`, or `obj`. For example,

```cpp
unsigned int n_binary = 0;
for (const auto& var : model.vars()) {
    if (model.get_var_type(var) == Binary) {
        ++n_binary;
    }
}
```

The output stream operator `operator<<(std::ostream&, const Model&)`
writes a human-readable representation of the model and is useful for
debugging.

\subsection lib_milp_modeling_model_copy Copying and moving

The copy constructor of `Model` is private. A deep copy is produced by
the explicit `Model::copy()` method, and models are movable. This
convention makes copies visible in the source code and avoids accidental
model duplication across function arguments. For example,

```cpp
Model copy_and_relax(const Model& t_model) {
    auto result = t_model.copy();
    for (const auto& var : result.vars()) {
        result.set_var_type(var, Continuous);
    }
    return std::move(result);
}

auto model                 = GLPK::read_from_file(env, "problem.lp");
auto continuous_relaxation = copy_and_relax(model);
```

The returned model is independent of its source and may be modified
without altering it.

\section lib_milp_modeling_vars Variables

A decision variable is represented by the `Var` class. A variable has a
lower bound, an upper bound, a type (`Continuous`, `Integer`, or
`Binary`), an objective coefficient, and an optional name. All bounds may
lie in \f$[-\mathtt{Inf}, \mathtt{Inf}]\f$ where `Inf` is the sentinel
`1e20` (not IEEE infinity). The default name of a variable not given
explicitly is `x_i` where `i` is the variable's identifier.

\subsection lib_milp_modeling_vars_create Creating variables

Two equivalent entry points are provided. The first constructs the
variable through `Model::add_var`,

```cpp
const auto x = model.add_var(0, Inf, Continuous, 2, "x");
```

The second constructs the variable in the environment first and attaches
it to a model afterwards,

```cpp
Var x(env, 0, Inf, Continuous, 2, "x");
model.add(x);
```

The second form exposes the *default version* mechanism: a variable
constructed in an environment carries an initial configuration — here,
bounds \f$[0, +\infty)\f$, type `Continuous`, objective coefficient `2`,
and empty column — that is used when the variable is added to a model
without an override. The variable can then join further models, each
with its own version of bounds, type, and objective coefficient.

A variable can also be added together with a column of coefficients in
the constraint matrix. The column is a `LinExpr<Ctr>`, which is built
with the same arithmetic operators as a `LinExpr<Var>`,

```cpp
const std::vector<Ctr> ctrs = /* ... */;
LinExpr<Ctr> column = -ctrs[0] + 2 * ctrs[1] + 3 * ctrs[2];
Var x(env, 0, Inf, Integer, -1, std::move(column), "x");
model.add(x);
```

A per-model override is given to `Model::add` by passing a `TempVar`,

```cpp
model.add(x, TempVar(0, Inf, Continuous, 2, LinExpr<Ctr>()));
```

`TempVar` is a lightweight carrier for the attributes used to instantiate
a model-specific version.

\subsection lib_milp_modeling_vars_multi Indexed sets of variables

Multidimensional variable sets are built with `Var::make_vector` or
`Model::add_vars` and a `Dim<N>` descriptor for their shape. For
example, a \f$2 \times 3\f$ grid of continuous variables,

```cpp
const auto x = model.add_vars(Dim<2>(2, 3), 0, Inf, Continuous, 0, "x");
std::cout << x[0][0].name() << '\n';
```

The equivalent environment-first form is

```cpp
const auto x = Var::make_vector(env, Dim<2>(2, 3), 0, Inf, Continuous, 0, "x");
model.add_vector<Var, 2>(x);
```

The result supports `x[i][j]`-style indexing and can be iterated over
dimension by dimension.

\subsection lib_milp_modeling_vars_access Accessing variables

A `Var` carries two immutable attributes — its name and its environment
identifier — while every other attribute is model-specific and accessed
through the owning `Model`.

| Method | Attribute |
|--------|-----------|
| `model.get_var_lb(x)`     | Lower bound |
| `model.get_var_ub(x)`     | Upper bound |
| `model.get_var_obj(x)`    | Objective coefficient |
| `model.get_var_type(x)`   | `Continuous`, `Integer`, or `Binary` |
| `model.get_var_column(x)` | Column in the constraint matrix |
| `model.get_var_index(x)`  | Current model index |

For example,

```cpp
for (const auto& var : model.vars()) {
    const double lb = model.get_var_lb(var);
    const double ub = model.get_var_ub(var);
    if (is_neg_inf(lb) && is_pos_inf(ub)) {
        std::cout << var.name() << " is free.\n";
    }
}
```

Indices are stable as long as no variable is removed. The call
`model.get_var_by_index(i)` recovers the variable with current index
`i`.

\subsection lib_milp_modeling_vars_modify Modifying variables

Model-specific attributes are modified through `model.set_var_<attr>`
methods. For instance,

```cpp
model.set_var_obj(x[0], 5);
model.set_var_lb(x[1], -Inf);
model.set_var_type(x[2], Binary);
```

The modifications propagate to the attached optimizer; see
\ref lib_milp_optimizers_reoptimize for the re-optimization contract.

\subsection lib_milp_modeling_vars_remove Removing variables

`Model::remove(var)` removes the variable from the model and updates
every linear and quadratic constraint that references it. `Model::has(var)`
tests membership. A variable involved in an SOS constraint cannot be
removed directly; the enclosing SOS constraint must be removed first.

\section lib_milp_modeling_expr Expressions

Objective functions, constraint rows, and variable columns are built from
three expression types.

| Type | Content |
|------|---------|
| `LinExpr<T>`  | Linear combination of objects of type `T` |
| `AffExpr<T>`  | Linear expression plus a scalar constant |
| `QuadExpr<T>` | Quadratic terms plus an affine expression |

For model expressions, the template parameter is `Var`. The specialization
`LinExpr<Ctr>` represents a column of the linear constraint matrix.

\subsection lib_milp_modeling_expr_build Building expressions

The idiomatic construction uses overloaded arithmetic operators. With `x`,
`y`, `z` declared as `Var`,

```cpp
LinExpr<Var>  linear    = 2 * x - 3 * y + z;
AffExpr<Var>  affine    = 4 + linear;
QuadExpr<Var> quadratic = x * x + 2 * x * y + affine;
```

Addition and subtraction combine compatible expressions; scalar
multiplication preserves the expression category; the product of two
variables, or of a variable and a linear/affine expression, produces a
`QuadExpr`.

Expressions are value types and can also be built incrementally,

```cpp
LinExpr<Var> activity;
activity += 2 * x;
activity -= y;
activity += z;

AffExpr<Var> shifted = activity;
shifted.constant() = 5;
```

The accessors `AffExpr::linear()` and `AffExpr::constant()` give access to
the two parts of an affine expression. The affine part of a quadratic
expression is `QuadExpr::affine()`.

\subsection lib_milp_modeling_expr_sum Indexed sums

The macro `idol_Sum` builds an expression by evaluating a term over an
iterable range. For example, \f$\sum_{i=0}^{n-1} c_i x_i\f$,

```cpp
const unsigned int        n    = 4;
const std::vector<double> cost = { 1, 3, 2, 5 };

const auto x = model.add_vars(Dim<1>(n), 0, Inf, Continuous, 0, "x");

model.set_obj_expr(idol_Sum(i, Range(n), cost[i] * x[i]));
```

`Range(n)` iterates over \f$\{0, 1, \dots, n-1\}\f$. Any non-destructive
iterable may be used; an empty range produces a zero expression of the
inferred type.

\subsection lib_milp_modeling_expr_inspect Inspecting and modifying terms

A linear expression is a sparse container, iterable in term order,

```cpp
LinExpr<Var> expression = 2 * x + 3 * y;

std::cout << "coefficient of x: " << expression.get(x) << '\n';
expression.set(y, -1);

for (const auto& [var, coefficient] : expression) {
    std::cout << coefficient << " * " << var.name() << '\n';
}
```

Querying a missing term with `get` returns zero; setting a coefficient to
zero removes the sparse term. Quadratic terms follow the same iteration
pattern; each key is a `CommutativePair<Var>` with `first` and `second`
members.

Expressions are not attached to any model by themselves; they become part
of a model only when passed to `set_obj_expr`, `add_ctr`, `add_qctr`, or a
variable column.

\section lib_milp_modeling_ctrs Constraints

idol represents linear constraints with `Ctr`, quadratic constraints with
`QCtr`, and special-ordered-set constraints with `SOSCtr`. As with
variables, each constraint has an environment-wide identity and
model-specific attributes.

\subsection lib_milp_modeling_ctrs_linear Linear constraints

A linear constraint \f$a^\top x \le b\f$ is written as a comparison of
affine expressions, and passed to `Model::add_ctr`,

```cpp
const auto capacity = model.add_ctr(2 * x + y <= 10, "capacity");
const auto balance  = model.add_ctr(x - y == 0, "balance");
const auto demand   = model.add_ctr(x + y >= 3, "demand");
```

Constants may appear on either side of the comparison; variable terms are
moved to the left-hand side, constants to the right. The sense of a
constraint is one of `LessOrEqual`, `GreaterOrEqual`, or `Equal`.

As with variables, a constraint can also be constructed in the
environment and added to a model afterwards,

```cpp
Ctr linking(env, x + 2 * y <= 8, "linking");
model.add(linking);
```

The expression must reference variables that already belong to the model.

Row, right-hand side, sense, and index are read and written through the
model,

```cpp
const auto   row  = model.get_ctr_row(capacity);
const double rhs  = model.get_ctr_rhs(capacity);
const auto   type = model.get_ctr_type(capacity);

model.set_mat_coeff(capacity, y, 4);
model.set_ctr_rhs(capacity, 12);
model.set_ctr_type(capacity, GreaterOrEqual);
model.set_ctr_row(capacity, 3 * x + 4 * y);
```

Dual multipliers and Farkas certificates are exposed through
`model.get_ctr_dual(ctr)` and `model.get_ctr_farkas(ctr)` when the attached
optimizer and the current status provide them; see
\ref lib_milp_optimizers_results.

\subsection lib_milp_modeling_ctrs_quadratic Quadratic constraints

A quadratic constraint stores a `QuadExpr<Var>` and a sense; the
expression is interpreted relative to zero. For instance,
\f$x^2 + y \le 10\f$ is

```cpp
const auto quadratic = model.add_qctr(x * x + y - 10, LessOrEqual, "quadratic");
```

The current `Model` API does not expose setters for the expression or
sense of an existing quadratic constraint. A different quadratic
constraint is obtained by removing the existing one and adding a new one.
Solver support for quadratic constraints depends on the attached
optimizer.

\subsection lib_milp_modeling_ctrs_sos Special-ordered-set constraints

An SOS1 constraint requires that at most one of its variables is nonzero;
an SOS2 constraint requires that at most two adjacent variables, in
weight order, are nonzero. The constructor takes a Boolean whose value is
`true` for SOS1 and `false` for SOS2,

```cpp
const auto lambda = model.add_vars(Dim<1>(3), 0, 1, Continuous, 0, "lambda");

const auto sos1 = model.add_sosctr(
    true,
    { lambda[0], lambda[1], lambda[2] },
    { 1, 2, 3 },
    "choose_one"
);
```

An SOS constraint must contain at least two variables that already belong
to the model, and its variable and weight vectors must have equal length.
Solver support for SOS constraints is optimizer-specific.

\section lib_milp_modeling_obj The Objective Function

The objective of a model is stored as a `QuadExpr<Var>` so that linear,
affine, and quadratic objectives share one interface. A fresh model has
the zero objective. The complete expression is set through
`Model::set_obj_expr`,

```cpp
model.set_obj_expr(2 * x + 3 * y + 5);
model.set_obj_expr(x * x + 2 * x * y + y * y - 4 * x);
```

The objective is read through `Model::get_obj_expr()`, and its linear
coefficient and constant can be updated in place,

```cpp
const auto& objective = model.get_obj_expr();
const double constant    = objective.affine().constant();
const double coefficient = model.get_var_obj(x);

model.set_var_obj(x, -2);
model.set_obj_const(10);
```

Whether a particular objective can be solved depends on the attached
optimizer. The model may represent a quadratic objective even if the
selected solver does not support it.

Every model minimizes its objective. To maximize a quantity, negate it
explicitly in the objective expression.

\section lib_milp_modeling_annotations Annotations

An annotation is a typed label that associates a value with each
optimization object. It is the primary mechanism used by idol to
communicate problem structure to algorithmic optimizers such as
Dantzig-Wolfe decomposition or PADM.

\subsection lib_milp_modeling_annotations_create Creating an annotation

An annotation is an instance of `Annotation<ValueT>`, created in an
environment with a name and, optionally, a default value returned when
the annotation has not been set on an object,

```cpp
Annotation<unsigned int> block(env, "block");                // no default
Annotation<unsigned int> block_with_default(env, "block", 0u); // default 0
```

The annotation object must outlive every object it labels, and must share
the environment of those objects.

\subsection lib_milp_modeling_annotations_use Reading and writing

Any optimization object derived from `Object` — including `Var` and `Ctr`
— exposes `object.set(annotation, value)` and `object.get(annotation)`.
The value is stored in the object's version inside the environment, not
in a specific model,

```cpp
const auto x = model.add_var(0, Inf, Continuous, 0, "x");
const auto y = model.add_var(0, Inf, Continuous, 0, "y");
const auto c = model.add_ctr(x + y <= 10, "c");

Annotation<unsigned int> block(env, "block", 0u);

x.set(block, 1u);
c.set(block, 1u);

std::cout << x.get(block) << '\n'; // 1
std::cout << y.get(block) << '\n'; // 0 (default)
```

\subsection lib_milp_modeling_annotations_decomp Decomposition convention

Decomposition algorithms such as `DantzigWolfeDecomposition` and `PADM`
read annotations to assign variables and constraints to subproblems. The
convention for Dantzig-Wolfe is to leave master objects at the special
value `MasterId` and label subproblem objects with an integer identifier
starting from zero,

```cpp
Annotation<unsigned int> decomposition(env, "decomposition", MasterId);

x.set(decomposition, 0u);
linking_ctr.set(decomposition, 0u);
```

An annotation itself carries no algorithmic semantics; its interpretation
is defined by the optimizer that reads it. A complete Dantzig-Wolfe setup
is given in \ref lib_milp_branch_and_price.
