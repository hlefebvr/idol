\page cli_reference Command Reference
\brief Complete reference for all idol_cl commands, options and exit codes.

\tableofcontents

`idol_cl` is the command-line interface for idol. It is organised as a
two-level hierarchy: a **problem class** (`milp`, `bilevel`, `robust`) followed
by a **subcommand** (`solve`, `list`, or `robust show`).

```text
idol_cl [GLOBAL OPTIONS] <problem> <subcommand> [file] [OPTIONS]
```

---

\section cli_ref_global Global Options

These options are accepted before the problem class and apply to every invocation.

| Option | Description |
|:-------|:------------|
| `-h`, `--help` | Print help and exit. |
| `--help-all` | Print help for all subcommands and exit. |
| `-v`, `--version` | Print the version and detected solver versions. |
| `-c FILE`, `--config FILE` | Load options from an `.ini` configuration file. |

Any option that appears in a subcommand (e.g. `--method`, `--time-limit`) may also
be stored in the `.ini` file and loaded with `--config`. Command-line flags
override file values.

---

\section cli_ref_milp milp

Solves or lists methods for a mixed-integer linear program stored in an `.lp` or
`.mps` file.

\subsection cli_ref_milp_solve milp solve \<file\>

```shell
idol_cl milp solve model.lp [OPTIONS]
idol_cl milp solve model.mps [OPTIONS]
```

| Option | Type | Default | Description |
|:-------|:-----|:--------|:------------|
| `--method` | string | auto | Solver: `Gurobi`, `HiGHS`, `GLPK`, `Cplex`, `JuMP`. |
| `--time-limit` | seconds | none | Wall-clock time limit. |
| `--thread-limit` | integer | 1 | Maximum number of threads. |
| `--tol-feasibility` | float | solver default | Feasibility tolerance. |
| `--save-primal` | file | — | Write the incumbent to a `.sol` file. |
| `--csv-report` | flag | off | Print a one-line CSV summary after solving. |
| `--default-method` | string | — | MILP solver used for internal sub-problems (e.g. inside decompositions). |
| `--julia-using` | string | — | Comma-separated Julia modules to load (JuMP only). |
| `--jump-optimizer` | string | — | JuMP optimizer name (required with `--method JuMP`). |

\subsection cli_ref_milp_list milp list \<file\>

```shell
idol_cl milp list model.lp
```

Lists all methods that are applicable to the detected problem type, together with
their requirements and whether each requirement is currently satisfied.
Accepts the same file and common options as `solve` (except `--save-primal`).

---

\section cli_ref_bilevel bilevel

Solves or lists methods for a bilevel problem described by an `.lp`/`.mps` file
(the single-level relaxation) and an `.aux` file (the follower structure).

\subsection cli_ref_bilevel_solve bilevel solve \<file\>

```shell
idol_cl bilevel solve model.mps --aux follower.aux [OPTIONS]
```

| Option | Type | Default | Description |
|:-------|:-----|:--------|:------------|
| `--aux` | file | — | `.aux` file describing the lower-level structure. Mutually exclusive with `--ce`. |
| `--method` | string | auto | Bilevel method (see table below). |
| `--default-method` | string | — | MILP solver for internal sub-problems. |
| `--time-limit` | seconds | none | Wall-clock time limit. |
| `--thread-limit` | integer | 1 | Maximum number of threads. |
| `--save-primal` | file | — | Write the incumbent to a `.sol` file. |
| `--csv-report` | flag | off | Print a one-line CSV summary. |
| `--pessimistic` | flag | off | Solve the pessimistic variant (requires no coupling constraints). |
| `--no-kleinert-vi` | flag | off | Disable the Kleinert et al. (2020) valid inequality for KKT methods. |
| `--bound-provider` | positive number or file | — | Certified uniform absolute KKT bound, or a file with individual bounds for `KKT_BigM`. |

**Available methods:**

| `--method` | Lower level | Requirements |
|:-----------|:------------|:-------------|
| `Beers` | Continuous LP | Beers installed; continuous leader variables |
| `MibS` | Integer | MibS installed |
| `KKT_SOS1` | Continuous LP | Solver with SOS1 (Gurobi, CPLEX) |
| `KKT_BigM` | Continuous LP | `--bound-provider` file |
| `KKT_NLP` | Continuous LP | Nonlinear-capable solver |
| `StrongDuality` | Continuous LP | — |

\subsection cli_ref_bilevel_list bilevel list \<file\>

```shell
idol_cl bilevel list model.mps --aux follower.aux
```

Lists all applicable methods for the problem, with requirement checks.

---

\section cli_ref_robust robust

Solves or lists methods for a static or two-stage robust problem.
Problem type is inferred from the presence of `--aux`:

- **No `--aux`** → static (single-stage) robust problem.
- **With `--aux`** → two-stage robust problem.

\subsection cli_ref_robust_solve robust solve \<file\>

```shell
# Static robust
idol_cl robust solve model.mps --par params.par --unc uncertainty.mps [OPTIONS]

# Two-stage robust
idol_cl robust solve model.mps --aux stages.aux --par params.par --unc uncertainty.mps [OPTIONS]
```

| Option | Type | Default | Description |
|:-------|:-----|:--------|:------------|
| `--aux` | file | — | `.aux` file marking second-stage variables and constraints. |
| `--par`, `--uncertainty-param` | file | — | `.par` file describing where uncertainty enters the model. Required together with `--unc`. |
| `--unc`, `--uncertainty-set` | file | — | `.mps`/`.lp` file for the uncertainty set. Required together with `--par`. |
| `--algorithm` | `Benders`, `CCG`, `SICG`, `BBBB` | — | Main two-stage robust algorithm. Use with `--separation`. |
| `--separation` | string | — | Adversarial formulation; `feasibility,optimality` selects a pair. `BBBB` accepts `DW` or `CVCCG`. |
| `--separation-type` | `unified`, `sequential`, `feasibility`, `optimality` | `sequential` | `D-MILP` and `CVCCG` support unified separation. `optimality` requires `--complete-recourse`. `feasibility` requires zero second-stage and uncertain objective coefficients. |
| `--verification` | `systematic`, `lazy`, `deferred` | `lazy` | ALD penalty certification mode. |
| `--heuristic` | `on`, `off`, `adm,first-violated` | `off` | `on` enables ADM candidate separation in CCG or mountain climbing in SICG. `adm,first-violated` also stops exact optimality separation at the first violated scenario. CCG ADM currently requires complete recourse, continuous recourse and uncertainty-independent recourse objective coefficients. |
| `--inexact` | `on`, `off` | `off` | Use the inexact CCG master strategy. |
| `--rho` | positive number | — | Certified exact penalty for `ALD-BigM` or `ALD-D`. |
| `--method` | string | auto | Legacy combined method name; cannot be combined with `--algorithm`. |
| `--default-method` | string | — | MILP solver for internal sub-problems. |
| `--time-limit` | seconds | none | Wall-clock time limit. |
| `--thread-limit` | integer | 1 | Maximum number of threads. |
| `--complete-recourse` | flag | off | Signal that the second stage always has a feasible solution (required by `CCG_MibS`; skips feasibility separation for CCG/SICG KKT and `SICG_Dual`, `CCG_MibS` and `CCG_ALD`). |
| `--zero-one-polytope` | flag | off | Assert that the continuous uncertainty set has only binary vertices. Applies only with continuous recourse and uncertainty in right-hand sides or coefficients of first-stage variables. |
| `--n-policies` | integer | — | Number of policies for K-adaptability approaches. |
| `--oracle` | string | auto | Node oracle of `BBBB`: `cut-generation` (objective uncertainty, continuous uncertainty set; branching on the convex combination of the cuts), `dantzig-wolfe` (binary uncertainty) or `critical-value`. By default, chosen in this order from the problem. |
| `--iis` | flag | off | With `BBBB --oracle dantzig-wolfe`, use adaptive IIS-selected centroid branching. Requires an IIS-capable master solver (for example `--default-method Gurobi`); otherwise falls back to the all-cut centroid. |
| `--bbbb-branching` | string | `centroid` | `BBBB` branching: `centroid`, `meb` (greedy exclusion using up to three binary fixings), or `mdb` (two-variable discrimination). The latter two require binary first-stage decisions and cannot be combined with `--iis`. |
| `--bbbb-node-selection` | string | `best-bound` | `BBBB` node selection: `best-bound` or `depth-first`. |
| `--bbbb-branch-diagnostics` | file | — | Write a CSV trace of centroid or multiway branches and evaluated child bounds. Requires the `dantzig-wolfe` or `critical-value` oracle. |
| `--save-primal` | file | — | Write the incumbent to a `.sol` file. |
| `--csv-report` | flag | off | Print a one-line CSV summary. |
| `--bound-provider` | positive number or file | — | Certified uniform absolute KKT bound, or a file with individual bounds. Bounds must cover every generated separation model. |

**Two-stage command examples:**

```shell
idol_cl robust solve model.mps --aux stages.aux --par params.par --unc uncertainty.mps \
    --algorithm SICG --separation D-KKT-SOS1 --complete-recourse --heuristic on

idol_cl robust solve model.mps --aux stages.aux --par params.par --unc uncertainty.mps \
    --algorithm CCG --separation KKT-BigM,D-MILP --bound-provider 100 --inexact on

idol_cl robust solve model.mps --aux stages.aux --par params.par --unc uncertainty.mps \
    --algorithm CCG --separation D-KKT-SOS1,D-MILP --separation-type sequential \
    --bound-provider bounds.txt

idol_cl robust solve model.mps --aux stages.aux --par params.par --unc uncertainty.mps \
    --algorithm CCG --separation ALD --verification deferred

idol_cl robust solve model.mps --aux stages.aux --par params.par --unc uncertainty.mps \
    --algorithm CCG --separation ALD-BigM --rho 100

idol_cl robust solve model.mps --aux stages.aux --par params.par --unc uncertainty.mps \
    --algorithm CCG --separation ALD-D --rho 100 --complete-recourse

idol_cl robust solve model.mps --aux stages.aux --par params.par --unc uncertainty.mps \
    --algorithm BBBB --separation CVCCG
```

Numerical `--bound-provider` and `--rho` values must be certified for the instance; insufficient bounds can invalidate a result.

| `--separation` | Uncertainty | Recourse | Additional requirement |
|:---------------|:------------|:---------|:-----------------------|
| `KKT-NLP`, `KKT-SOS1`, `KKT-BigM` | Continuous or integer | Continuous | NLP solver, SOS1 solver, or valid KKT bounds, respectively |
| `SD-NLP`, `SD-MILP` | Continuous or binary | Continuous | NLP solver or binary uncertainty with valid product bounds |
| `D-NLP`, `D-MILP` | Continuous or binary | Continuous | Affine objective uncertainty is supported; D-MILP needs binary uncertainty or a certified binary-vertex polytope, and valid dual bounds |
| `D-KKT-NLP`, `D-KKT-SOS1`, `D-KKT-BigM`, `D-SD-NLP`, `D-BEERS` | Continuous | Continuous | Uncertainty-independent recourse objective coefficients; NLP, SOS1, big-M, or BEERS backend as named |
| `BEERS` | Continuous | Continuous | BEERS installed |
| `MibS` | Integer | Continuous or integer | MibS installed |
| `D-MILP` with `--separation-type unified` | Binary | Continuous | Dualize the unified feasibility/optimality separation LP and linearize binary uncertainty products; bounds are derived internally |
| `ALD-D` | Binary | Continuous | Dualized augmented Lagrangian with uncertainty-independent recourse objective and certified exact `--rho` |
| `ALD`, `ALD-BigM` | Binary | Continuous or integer | ALD uses SOS1 for penalty verification; ALD-BigM needs certified exact `--rho` |
| `CVCCG` | Binary or integer | Continuous or integer | CCG needs complete recourse, integer first-stage decisions and no matrix uncertainty; BBBB uses it as node oracle |

**Legacy `--method` names:**

| `--method` | Problem | Uncertainty | 2nd stage | Requirements |
|:-----------|:--------|:------------|:----------|:-------------|
| `CG_Indicator` | Static | Any | — | — |
| `CCG_KKT_SOS1` | Two-stage | Any integer/continuous | Continuous | Solver with SOS1 |
| `CCG_KKT_BigM` | Two-stage | Any integer/continuous | Continuous | Valid `--bound-provider` file |
| `CCG_Farkas` | Two-stage | Binary / {0,1} polytope | Continuous | — |
| `SICG_Farkas` | Two-stage | Binary | Continuous | No objective uncertainty |
| `SICG_Dual` | Two-stage | Binary | Continuous | No objective uncertainty; valid dual bounds in `--bound-provider` file |
| `SICG_KKT_SOS1` | Two-stage | Any integer/continuous | Continuous | Solver with SOS1 |
| `SICG_KKT_BigM` | Two-stage | Any integer/continuous | Continuous | Valid `--bound-provider` file |
| `CCG_MibS` | Two-stage | General integer | Any | MibS, `--complete-recourse` |
| `CCG_ALD` | Two-stage | Binary | Any | Solver with SOS1 |
| `CCG_ALD_Systematic` | Two-stage | Binary | Any | Solver with SOS1; verify every outer adversary solve |
| `CCG_ALD_Lazy` | Two-stage | Binary | Any | Solver with SOS1; same configuration as `CCG_ALD` |
| `CCG_ALD_Deferred` | Two-stage | Binary | Any | Solver with SOS1; defer penalty certification |
| `Convexification` | Two-stage | Continuous, objective only | Continuous | — |
| `BBBB` | Two-stage | Binary or general integer; continuous with objective uncertainty only | Any | Integer first-stage variables; see `--oracle` |

If idol_cl was built with [CMR](https://github.com/discopt/cmr), it tests a continuous uncertainty set for total unimodularity before method selection. Integral constraint right-hand sides and explicit 0–1 variable bounds are also required. When the test succeeds and recourse is continuous with uncertainty only in right-hand sides or coefficients of first-stage variables, idol_cl uses binary uncertainty variables, enabling methods that require them. Without CMR, `--zero-one-polytope` provides the manual assertion for this same problem class. A failed or timed-out CMR test leaves the uncertainty set continuous. Objective uncertainty, uncertainty in coefficients of second-stage variables, and integer recourse do not qualify for this conversion.

\subsection cli_ref_robust_list robust list \<file\>

```shell
idol_cl robust list model.mps --par params.par --unc uncertainty.mps
idol_cl robust list model.mps --aux stages.aux --par params.par --unc uncertainty.mps
idol_cl robust show model.mps --aux stages.aux --par params.par --unc uncertainty.mps
```

`robust show` reports detected stages, recourse and uncertainty types, and the available algorithm families before listing legacy method applicability.

---

\section cli_ref_formats File Formats

| Extension | Used for | Reference |
|:----------|:---------|:----------|
| `.lp` / `.mps` | MILP model (single-level relaxation for bilevel/robust) | \ref cli_milp_basics |
| `.aux` | Bilevel follower structure; two-stage second-stage assignments | \ref cli_bilevel_basics |
| `.par` | Uncertainty parameterization (where \\(u\\) enters the model) | \ref cli_robust_basics |
| `.sol` | Primal solution output (Gurobi SOL format, written by `--save-primal`) | — |
| `.ini` | Configuration file for `--config` | — |

---

\section cli_ref_exit Exit Codes

| Code | Meaning |
|:-----|:--------|
| `0` | Solve completed (status may be `Optimal`, `Feasible`, `Infeasible`, `Unknown`, etc.) |
| `1` | Fatal error (bad arguments, missing file, solver exception) |

A non-optimal or time-limited result exits with code `0`; code `1` is reserved
for failures that prevented the solver from running at all.
