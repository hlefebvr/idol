\page cli_reference Command Reference
\brief Complete reference for all idol_cl commands, options and exit codes.

\tableofcontents

`idol_cl` is the command-line interface for idol. It is organised as a
two-level hierarchy: a **problem class** (`milp`, `bilevel`, `robust`) followed
by a **subcommand** (`solve` or `show`).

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

Any option that appears in a subcommand (e.g. `--solver`, `--time-limit`) may also
be stored in the `.ini` file and loaded with `--config`. Command-line flags
override file values.

---

\section cli_ref_milp milp

Solves or shows solvers for a mixed-integer linear program stored in an `.lp` or
`.mps` file.

\subsection cli_ref_milp_solve milp solve \<file\>

```shell
idol_cl milp solve model.lp [OPTIONS]
idol_cl milp solve model.mps [OPTIONS]
```

| Option | Type | Default | Description |
|:-------|:-----|:--------|:------------|
| `--time-limit` | seconds | none | Wall-clock time limit. |
| `--thread-limit` | integer | 1 | Maximum number of threads. |
| `--tol-feasibility` | float | solver default | Feasibility tolerance. |
| `--tol-optimality`, `--tol-integrality` | nonnegative float | optimizer default | Optimality and integrality tolerances. |
| `--tol-mip-relative-gap`, `--tol-mip-absolute-gap` | nonnegative float | optimizer default | Relative and absolute MIP gap tolerances. |
| `--save-primal` | file | — | Write the incumbent to a `.sol` file. |
| `--json-output` | file | — | Write the result, configuration, named solutions, and available optimizer metrics as JSON. |
| `--solver` | string | auto | General solver fallback, e.g. `Gurobi`, `SCIP`, `HiGHS`, `GLPK`, or `JuMP`. |
| `--lp-solver`, `--milp-solver`, `--nlp-solver` | string | — | Override `--solver` for LP, integer/SOS, or nonlinear models, respectively. |
| `--julia-using` | string | — | Comma-separated Julia modules to load (JuMP only). |
| `--jump-optimizer` | string | — | JuMP optimizer name (required when a solver option selects JuMP). |

\subsection cli_ref_milp_show milp show [file]

```shell
idol_cl milp show model.lp
```

Shows all solvers that are applicable to the detected problem type, together with
their requirements and whether each requirement is currently satisfied.
Accepts the same file and common options as `solve` (except `--save-primal`).

---

\section cli_ref_bilevel bilevel

Solves or shows methods for a bilevel problem described by an `.lp`/`.mps` file
(the single-level relaxation) and an `.aux` file (the follower structure).

\subsection cli_ref_bilevel_solve bilevel solve \<file\>

```shell
idol_cl bilevel solve model.mps --aux follower.aux [OPTIONS]
```

| Option | Type | Default | Description |
|:-------|:-----|:--------|:------------|
| `--aux` | file | — | `.aux` file describing the lower-level structure. Mutually exclusive with `--ce`. |
| `--algorithm` | string | auto | Direct bilevel algorithm (see table below). |
| `--solver` | string | auto | General solver fallback for idol subproblems. |
| `--lp-solver`, `--milp-solver`, `--nlp-solver` | string | — | Override the fallback by generated model type. MibS's feasibility checker uses `--milp-solver`. |
| `--time-limit` | seconds | none | Wall-clock time limit. |
| `--thread-limit` | integer | 1 | Maximum number of threads. |
| `--tol-feasibility`, `--tol-optimality`, `--tol-integrality` | nonnegative float | optimizer default | Feasibility, optimality and integrality tolerances. |
| `--tol-mip-relative-gap`, `--tol-mip-absolute-gap` | nonnegative float | optimizer default | Relative and absolute MIP gap tolerances. |
| `--save-primal` | file | — | Write the incumbent to a `.sol` file. |
| `--json-output` | file | — | Write the result, configuration, named solutions, and available optimizer metrics as JSON. |
| `--pessimistic` | flag | off | Solve the pessimistic variant (requires no coupling constraints). |
| `--no-kleinert-vi` | flag | off | Disable the Kleinert et al. (2020) valid inequality for KKT methods. |
| `--bound-provider` | positive number or file | — | Certified uniform absolute bound, or a file with individual bounds for `KKT-BigM` or `SD-MILP`. |

**Available algorithms:**

| `--algorithm` | Lower level | Requirements |
|:-----------|:------------|:-------------|
| `BEERS` | Continuous LP | Beers C API available at run time; continuous leader variables; native solver |
| `MibS` | Continuous or integer | MibS linked, integer linking variables; MILP feasibility checker |
| `KKT-SOS1` | Continuous LP | SOS1-capable MILP solver |
| `KKT-BigM` | Continuous LP | Certified `--bound-provider`; MILP solver |
| `KKT-NLP` | Continuous LP | Nonlinear-capable solver |
| `SD-NLP` | Continuous LP | Nonlinear-capable solver |
| `SD-MILP` | Continuous LP | Binary factors in every product and certified `--bound-provider` |
| `PADM` | Continuous or integer | Heuristic; may return only a feasible result |

`--solver` and the class-specific options select idol solvers for generated models. A class-specific choice takes precedence over `--solver`. BEERS uses its native engine; a direct `BEERS` solve rejects these options. MibS uses its native engine and uses the selected MILP solver for its feasibility checker.

\subsection cli_ref_bilevel_show bilevel show \<file\>

```shell
idol_cl bilevel show model.mps --aux follower.aux
```

Reports the detected leader, follower and linking structure, candidate algorithms and the selected default or explicit algorithm.

---

\section cli_ref_robust robust

Solves or shows methods for a static or two-stage robust problem.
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
| `--algorithm` | `Benders`, `CCG`, `SICG`, `BBBB`, `CG-Indicator`, `Convexification`, `k-adaptability` | — | Robust algorithm. Two-stage CCG/SICG/Benders also require `--separation`. |
| `--separation` | string | — | Adversarial formulation; `feasibility,optimality` selects a pair. `BBBB` accepts `DW` or `CVCCG`. |
| `--separation-type` | `unified`, `sequential`, `feasibility`, `optimality` | `sequential` | `unified` solves one continuous-recourse max-min violation problem with the selected compatible bilevel optimizer. `optimality` requires `--complete-recourse`. `feasibility` requires zero second-stage objective coefficients and no objective uncertainty. |
| `--violation-norm` | `l1`, `linf` | `l1` | Norm of the violation minimized by feasibility separation and by the phase-one problems of Benders cuts. With `linf` and `D-MILP`, the duals of the relaxed rows are bounded by one. |
| `--elastic-rows` | `all`, `linking` | `all` | Rows relaxed by feasibility separation and by the phase-one problems of Benders cuts. `linking` relaxes only the rows with first-stage variables; the other rows must be satisfiable for every scenario, and `D-MILP` then reads the bounds on their duals from `--bound-provider`. These bounds depend on `--violation-norm`: `linf` normalizes the duals of the relaxed rows by their l1 norm (their sum is at most one), `l1` bounds each by one. |
| `--verification` | `systematic`, `lazy`, `deferred` | `lazy` | Penalty certification timing for `ALD`; named ALD variants select their timing directly. |
| `--heuristic` | `off`, `ADM`, `first-violated`, `ADM,first-violated` | `off` | ADM candidate separation can precede the exact oracle in CCG, Benders, or SICG. Without complete recourse it proposes feasibility scenarios using unit-cost slacks, then optimality scenarios after the exact feasibility oracle certifies. `first-violated` stops the exact optimality oracle after finding a violation. ADM requires continuous recourse. |
| `--inexact` | `on`, `off` | `off` | Use the inexact master strategy with CCG or SICG. |
| `--pooled-separation` | `on`, `off` | `on` for SICG; `off` for Benders | Check Benders cuts for generated scenarios before the outer oracle. |
| `--cut-selection`, `--pool-expansion`, `--mountain-climbing` | `on`, `off` | Selection and expansion on for SICG; all off for Benders | Pooled cut strategies; each later option requires the earlier one. |
| `--intermediate-scenarios`, `--intermediate-cuts` | `on`, `off` | `off` | Retain intermediate mountain-climbing results. |
| `--solver` | string | auto | General fallback for idol's generated LP, MILP and nonlinear models. |
| `--lp-solver`, `--milp-solver`, `--nlp-solver` | string | — | Override the fallback by the generated model type. Native BEERS and MibS engines remain separate. |
| `--time-limit` | seconds | none | Wall-clock time limit. |
| `--thread-limit` | integer | 1 | Maximum number of threads. |
| `--tol-feasibility`, `--tol-optimality`, `--tol-integrality` | nonnegative float | optimizer default | Feasibility, optimality and integrality tolerances. |
| `--tol-mip-relative-gap`, `--tol-mip-absolute-gap` | nonnegative float | optimizer default | Relative and absolute MIP gap tolerances. |
| `--complete-recourse` | flag | off | Assert that every first-stage decision and uncertainty realization has feasible recourse. Required by some separations, including `MibS`; allows CCG and SICG to omit feasibility separation where supported. |
| `--zero-one-polytope` | flag | off | Assert that the continuous relaxation is the convex hull of binary uncertainty points. Applies only with continuous recourse, fixed objective and recourse coefficients, and uncertainty in right-hand sides or coefficients of first-stage variables. |
| `--n-policies` | integer | — | Number of policies for K-adaptability approaches. Required by `k-adaptability`. |
| `--kadaptability-optimizer` | `idol`, `idol-milp`, `cplex` | `idol` | How `k-adaptability` solves its formulation: the branch-and-bound of idol with LP nodes, the branch-and-bound of idol over scenario assignments with MILP nodes, or the branch-and-cut of CPLEX with control callbacks, as the original implementation. |
| `--iis` | flag | off | With `BBBB --separation DW`, use adaptive IIS-selected centroid branching. Requires an IIS-capable master solver (for example `--milp-solver Gurobi`); otherwise falls back to the all-cut centroid. |
| `--bbbb-branching` | string | `centroid` | `BBBB` branching: `centroid`, `meb` (greedy exclusion using up to three binary fixings), or `mdb` (two-variable discrimination). The latter two require binary first-stage decisions and cannot be combined with `--iis`. |
| `--bbbb-node-selection` | string | `best-bound` | `BBBB` node selection: `best-bound` or `depth-first`. |
| `--bbbb-threads` | positive integer | `1` | `BBBB`: number of threads exploring the tree after the root node. The exploration is not deterministic; the thread limit is shared by the node solves of the threads. |
| `--bbbb-branch-diagnostics` | file | — | Write a CSV trace of centroid or multiway branches and evaluated child bounds for `BBBB --separation DW` or `CVCCG`. |
| `--save-primal` | file | — | Write the incumbent to a `.sol` file. |
| `--json-output` | file | — | Write the result, configuration, named solutions, and available optimizer metrics as JSON. |
| `--json-include` | `solution-pool` | — | With CCG, Benders, or SICG, retain every completed master point in the indexed solution pool and report it in JSON. Requires `--json-output`. |
| `--bound-provider` | positive number or file | — | A numerical value supplies a user-certified exact penalty to `ALD-BigM` or `ALD-D`, or a uniform KKT/dual bound to other methods. A file supplies individual bounds. Each value must satisfy the selected algorithm's bound conditions. Feasibility and unified D-MILP derive their dual bounds internally. |

**Two-stage command examples:**

```shell
idol_cl robust solve model.mps --aux stages.aux --par params.par --unc uncertainty.mps \
    --algorithm SICG --separation D-KKT-SOS1 --complete-recourse --heuristic ADM

idol_cl robust solve model.mps --aux stages.aux --par params.par --unc uncertainty.mps \
    --algorithm CCG --separation KKT-BigM,D-MILP --bound-provider 100 --inexact on

idol_cl robust solve model.mps --aux stages.aux --par params.par --unc uncertainty.mps \
    --algorithm CCG --separation D-KKT-SOS1,D-MILP --separation-type sequential \
    --bound-provider bounds.txt

idol_cl robust solve model.mps --aux stages.aux --par params.par --unc uncertainty.mps \
    --algorithm CCG --separation ALD/D --complete-recourse

idol_cl robust solve model.mps --aux stages.aux --par params.par --unc uncertainty.mps \
    --algorithm CCG --separation ALD-BigM --bound-provider 100

idol_cl robust solve model.mps --aux stages.aux --par params.par --unc uncertainty.mps \
    --algorithm CCG --separation ALD-D --bound-provider 100 --complete-recourse

idol_cl robust solve model.mps --aux stages.aux --par params.par --unc uncertainty.mps --solver SCIP \
    --algorithm CCG --separation ALD/L-D --complete-recourse

idol_cl robust solve model.mps --aux stages.aux --par params.par --unc uncertainty.mps \
    --algorithm BBBB --separation CVCCG
```

Numerical `--bound-provider` values must be certified for the selected reformulation. In particular, a positive number alone is not proof that an ALD penalty is exact.

| `--separation` | Uncertainty | Recourse | Additional requirement |
|:---------------|:------------|:---------|:-----------------------|
| `KKT-NLP`, `KKT-SOS1`, `KKT-BigM` | Continuous or integer | Continuous | NLP solver, SOS1 solver, or valid KKT bounds, respectively |
| `SD-NLP`, `SD-MILP` | Continuous or binary | Continuous | NLP solver or binary uncertainty with valid product bounds |
| `D-NLP`, `D-MILP` | Continuous or binary | Continuous | D-MILP needs binary uncertainty or a certified binary-vertex polytope, and valid dual bounds |
| `D-KKT-NLP`, `D-KKT-SOS1`, `D-KKT-BigM`, `D-SD-NLP`, `D-BEERS` | Continuous | Continuous | Uncertainty-independent recourse objective coefficients; NLP, SOS1, big-M, or BEERS backend as named |
| `BEERS` | Continuous | Continuous | BEERS installed |
| `MibS` | Integer | Continuous or integer | MibS installed |
| `unified` separation | Matching method assumptions | Continuous | Reuses the selected bilevel reformulation; intrinsic dual bounds are used by D-MILP and SD-MILP, and intrinsic KKT bounds when recourse variables are bounded |
| `ALD-D` | Binary | Continuous | Direct dualized augmented Lagrangian, fixed recourse objective and a certified exact penalty supplied or deduced internally |
| `ALD/S-D`, `ALD/L-D`, `ALD/D-D` | Binary | Continuous | Direct dualized ALD with systematic, lazy or deferred penalty verification; fixed recourse objective |
| `ALD`, `ALD/L`, `ALD/D`, `ALD-BigM` | Binary | Continuous or integer | ALD timing is selected by `--verification`; `/L` is lazy, `/D` deferred; BigM uses a certified exact penalty |
| `CVCCG` | Binary or integer | Continuous or integer | CCG needs complete recourse, integer first-stage decisions and no matrix uncertainty; BBBB uses it as node oracle |

For a static robust model, `--algorithm CG-Indicator` is the default. `--algorithm Convexification` selects the convexification approach where its assumptions hold. `--algorithm k-adaptability` solves the K-adaptable problem with K = `--n-policies` by the branch-and-bound of Subramanyam, Gounaris and Wiesemann (2020), for a decision-independent and bounded uncertainty set; it gives an upper bound on the two-stage robust problem, which K-adaptability approximates. BBBB accepts `--separation CG`, `DW`, or `CVCCG`.

If idol_cl was built with [CMR](https://github.com/discopt/cmr), it tests the continuous relaxation of a binary or continuous uncertainty set for total unimodularity. Integral right-hand sides and explicit 0–1 bounds are also required. With continuous recourse, fixed objective and recourse coefficients, and uncertainty only in right-hand sides or first-stage technology coefficients, a successful certificate lets each separation oracle use the binary set or its continuous hull as required. Without CMR, `--zero-one-polytope` asserts this property. A failed or timed-out test is inconclusive. The conversion does not apply to mixed-integer recourse.

CCG, SICG and Benders reject objective uncertainty. Other robust algorithms retain their documented objective-uncertainty support.

\subsection cli_ref_robust_show robust show \<file\>

```shell
idol_cl robust show model.mps --par params.par --unc uncertainty.mps
idol_cl robust show model.mps --aux stages.aux --par params.par --unc uncertainty.mps
```

`robust show` reports detected stages, recourse and uncertainty types, and the available algorithm families.

---

\section cli_ref_formats File Formats

| Extension | Used for | Reference |
|:----------|:---------|:----------|
| `.lp` / `.mps` | MILP model (single-level relaxation for bilevel/robust) | \ref cli_milp_basics |
| `.aux` | Bilevel follower structure; two-stage second-stage assignments | \ref cli_bilevel_basics |
| `.par` | Uncertainty parameterization (where \\(u\\) enters the model) | \ref cli_robust_basics |
| `.sol` | Primal solution output (Gurobi SOL format, written by `--save-primal`) | — |
| `.json` | Solve result, requested configuration, and available optimizer metrics (written by `--json-output`) | — |
| `.ini` | Configuration file for `--config` | — |

`--json-output` writes one JSON object after a solve. It includes `inputs`,
`configuration`, `result`, `metrics`, and `solutions`. Each solution has an index,
role, status, and a `values` object keyed by variable name. Robust solutions contain
first-stage variables only. With `--json-include solution-pool`, CCG, Benders, and
SICG also report master candidates, which are not certified robust incumbents.
`metrics.solutions` counts all exported pool entries when this option is enabled;
CCG/SICG report master solves and scenarios actually added by each separation
type, while BBBB reports created and solved nodes. Metrics unavailable for the
selected optimizer are omitted. Unavailable numerical results are `null`.

---

\section cli_ref_exit Exit Codes

| Code | Meaning |
|:-----|:--------|
| `0` | Solve completed (status may be `Optimal`, `Feasible`, `Infeasible`, `Unknown`, etc.) |
| `1` | Fatal error (bad arguments, missing file, solver exception) |

A non-optimal or time-limited result exits with code `0`; code `1` is reserved
for failures that prevented the solver from running at all.
