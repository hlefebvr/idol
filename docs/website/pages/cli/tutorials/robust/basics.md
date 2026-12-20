\page cli_robust_basics Basics
\brief Solve a static or two-stage robust program from the command line with `idol_cl`.

\tableofcontents

The purpose of this page is to solve a robust program from the command
line with `idol_cl` and read the output.
Two problem classes are covered: static robust optimization (a single
stage, decisions taken before the uncertainty is revealed) and
two-stage robust optimization (a first-stage decision followed by a
worst-case recourse decision).

Each class needs a different file set. The sections below describe
the formulation, the files, and the available methods.

\section cli_robust_basics_static Static Robust Optimization

\subsection cli_robust_basics_static_problem Formulation

A static robust optimization problem has the form

\f[
\begin{aligned}
\min_{x \in X}\quad & c^\top x \\
\text{s.t.}\quad    & \sum_{j=1}^n \bigl(\bar a_j + \hat a_j u_j\bigr)\, x_j \ge b, && \forall u \in U,
\end{aligned}
\f]

where \f$U\f$ is the uncertainty set — a (possibly infinite) family of
scenarios for the uncertain parameters \f$u\f$. idol represents a
static robust instance by three files: the *deterministic model* (an
`.mps` or `.lp` file for the nominal problem), the *uncertainty set*
(an `.mps` or `.lp` file for \f$U\f$), and a *parameterisation* file
(`.par`) that connects the two.

\subsection cli_robust_basics_static_example A first example

Consider the robust binary problem

\f[
\begin{aligned}
\min_{x, y}\quad & -x - 2 y \\
\text{s.t.}\quad & (1 + u_1) x + (1 + u_2) y \le 2, && \forall u \in U, \\
                 & x, y \in \{0, 1\},
\end{aligned}
\f]

with uncertainty set
\f$U = \bigl\{ u \in \{0, 1\}^2 \;:\; u_1 + u_2 \le 1 \bigr\}\f$.

The deterministic model goes into `model.mps`:

```text
NAME instance
ROWS
 N  OBJ
 L  c
COLUMNS
    __constant OBJ        1
    MARKER    'MARKER'                 'INTORG'
    x          OBJ        -1
    x          c          1
    y          OBJ        -2
    y          c          1
    MARKER    'MARKER'                 'INTEND'
RHS
    RHS       c          2
BOUNDS
 FX BND       __constant 0
 LI BND       x          0
 UI BND       x          1
 LI BND       y          0
 UI BND       y          1
ENDATA
```

The uncertainty set goes into `uncertainty.mps`:

```text
NAME instance-unc
ROWS
 N  OBJ
 L  budget
COLUMNS
    __constant OBJ        1
    MARKER    'MARKER'                 'INTORG'
    u_1        OBJ        0
    u_1        budget     1
    u_2        OBJ        0
    u_2        budget     1
    MARKER    'MARKER'                 'INTEND'
RHS
    RHS       budget     2
BOUNDS
 FX BND       __constant 0
 LI BND       u_1        0
 UI BND       u_1        1
 LI BND       u_2        0
 UI BND       u_2        1
ENDATA
```

The parameterisation file `params.par` tells idol where the uncertain
parameters enter the deterministic model. Here, they modify the
constraint matrix:

```text
@RHS
@OBJ
@MAT
c	y	u_2	1
c	x	u_1	1
```

For example, the line `c x u_1 1` states that the coefficient of
`x` in constraint `c` has an uncertain contribution equal to
\f$1 \cdot u_1\f$.

\subsection cli_robust_basics_static_par The `.par` file

The `.par` file is plain text composed of three tagged sections. A
section may be empty when no uncertainty of that type appears.

| Tag    | Role                                                 | Entry format              |
|--------|------------------------------------------------------|---------------------------|
| `@RHS` | uncertain right-hand sides                           | `<CTR>  <UNC_VAR>  <COEFF>` |
| `@OBJ` | uncertain objective coefficients                     | `<VAR>  <UNC_VAR>  <COEFF>` |
| `@MAT` | uncertain constraint-matrix coefficients             | `<CTR>  <VAR>  <UNC_VAR>  <COEFF>` |

`<CTR>` is a constraint name of the deterministic model, `<VAR>` is a
variable name of the deterministic model, `<UNC_VAR>` is a variable
name of the uncertainty-set model, and `<COEFF>` is a numeric
contribution.

See \ref cli_milp_basics for the `.mps` and `.lp` file formats.

\subsection cli_robust_basics_static_solve Solving

With the three files `model.mps`, `uncertainty.mps`, `params.par`,
the default solve is

```shell
idol_cl robust solve model.mps --par params.par --unc uncertainty.mps
```

The short aliases `--par` and `--unc` are equivalent to
`--uncertainty-param` and `--uncertainty-set`. To attach a time limit
and a specific method:

```shell
idol_cl robust solve model.mps --par params.par --unc uncertainty.mps \
    --time-limit 300 --method CG_Indicator
```

`idol_cl robust list model.mps --par params.par --unc uncertainty.mps`
reports every applicable method on the instance.

\section cli_robust_basics_aro Two-Stage Robust Optimization

\subsection cli_robust_basics_aro_problem Formulation

A two-stage robust optimization problem has the form

\f[
\min_{x \in X}\; c_x^\top x \;+\; \max_{u \in U}\; \min_{y \in Y(x, u)}\; c_y^\top y,
\f]

where \f$U\f$ is the uncertainty set, \f$X\f$ the first-stage
feasible region, and \f$Y(x, u)\f$ the recourse feasible region. The
format reuses the static-robust files above and adds a fourth file —
a `.aux` file — that identifies the second-stage variables and
constraints.

\subsection cli_robust_basics_aro_example A first example

Consider

\f[
\min_{x \in \mathbb{Z} \cap [0, 5]}\; 3 x
\;+\; \max_{u \in [0, 3]}\; \min_{y \ge 0}\;
\bigl\{\, 10 y \;:\; x + y \ge 5 + u \,\bigr\}.
\f]

The deterministic model (`model.mps`):

```text
NAME instance
ROWS
 N  OBJ
 G  demand
COLUMNS
    __constant OBJ        1
    x          OBJ        3
    x          demand     1
    y          OBJ        10
    y          demand     1
RHS
    RHS       demand     5
BOUNDS
 FX BND       __constant 0
 LI BND       x          0
 UI BND       x          5
 LO BND       y          0
ENDATA
```

The uncertainty set (`instance-unc.mps`):

```text
NAME instance-unc
ROWS
 N  OBJ
COLUMNS
    __constant OBJ        1
    u          OBJ        0
RHS
BOUNDS
 FX BND       __constant 0
 LO BND       u          0
 UP BND       u          3
ENDATA
```

The parameterisation (`params.par`), with uncertainty only on the
right-hand side of `demand`:

```text
@RHS
demand u 1
@OBJ
@MAT
```

The second-stage structure (`instance.aux`):

```text
@NUMVARS
1
@NUMCONSTRS
1
@VARSBEGIN
y    0
@VARSEND
@CONSTRSBEGIN
demand
@CONSTRSEND
@NAME
instance
@MPS
instance.mps
```

The `.aux` file format is documented in \ref cli_bilevel_basics (same
format as for bilevel). Second-stage objective coefficients must be
stored in the deterministic model and set to zero in the `.aux` file.
If a non-zero follower objective is supplied in `.aux`, the problem is
interpreted as a *robust bilevel* program with a wait-and-see
follower,

\f[
\min_{x \in X}\; c_x^\top x \;+\;
\max_{u \in U}\; \min_{y \in S(x, u)}\; c_y^\top y,
\f]

where \f$S(x, u) = \arg\min_{y'}\{\, d^\top y' \;:\; y' \in Y(x, u) \,\}\f$.

\subsection cli_robust_basics_aro_solve Solving

With the four files `model.mps`, `instance-unc.mps`, `params.par`,
`instance.aux`:

```shell
idol_cl robust solve model.mps \
    --aux instance.aux --par params.par --unc instance-unc.mps
```

A CCG formulation is selected with `--algorithm` and `--separation`:

```shell
idol_cl robust solve model.mps \
    --aux instance.aux --par params.par --unc instance-unc.mps \
    --algorithm CCG --separation KKT-SOS1
```

`idol_cl robust show model.mps --aux instance.aux --par params.par --unc instance-unc.mps`
reports detected assumptions and method choices. The older `--method CCG_KKT_SOS1` form remains available.

\section cli_robust_ccg_methods CCG Separation Methods

Column-and-constraint generation iteratively adds adversarial
scenarios and their recourse constraints until the gap closes. idol
ships several separation methods for two-stage problems; they differ in
their assumptions on the uncertainty set and the second stage.

| Method | Uncertainty set | Second stage | Extra requirement |
|:-------|:----------------|:-------------|:------------------|
| `KKT-NLP`, `KKT-SOS1`, `KKT-BigM` | Any (continuous or integer) | Continuous LP | NLP, SOS1, or valid KKT bounds |
| `SD-NLP`, `SD-MILP` | Continuous or binary | Continuous LP | NLP or binary uncertainty with valid bounds |
| `D-MILP` with `--separation-type unified` | Binary or certified \f$\{0,1\}\f$ polytope | Continuous LP | Unified feasibility and optimality separation |
| `D-NLP`, `D-MILP` | Continuous or binary | Continuous LP | Affine objective uncertainty; D-MILP needs binary uncertainty or certified binary vertices and valid dual bounds |
| `D-KKT-NLP`, `D-KKT-SOS1`, `D-KKT-BigM`, `D-SD-NLP`, `D-BEERS` | Continuous | Continuous LP | Uncertainty-independent recourse objective; matching solver and bounds |
| `BEERS` | Continuous | Continuous LP | BEERS installed |
| `MibS` | General integer | LP or MIP | MibS installed |
| `ALD`, `ALD-BigM` | Binary | LP or MIP | SOS1 verification or certified exact `--rho` |
| `ALD-D` | Binary | Continuous LP | Dualized augmented Lagrangian, constant recourse objective and certified exact `--rho` |
| `CVCCG` | Binary or integer | LP or MIP | CCG requires complete recourse, integer first-stage decisions and no matrix uncertainty |

**`CCG_KKT_SOS1`** solves the adversarial problem via its KKT
single-level reformulation with SOS1 complementarities. Requires a
solver with SOS1 support and a continuous recourse.

```shell
idol_cl robust solve model.mps --aux instance.aux --par params.par --unc instance-unc.mps \
    --algorithm CCG --separation KKT-SOS1
```

**`KKT-BigM`** uses big-M bounds supplied for the KKT models built by
the feasibility and optimality separators. `--bound-provider` accepts either a
certified uniform positive bound or a file with individual bounds. The bound
must cover both generated models, including any added feasibility slacks.

```shell
idol_cl robust solve model.mps --aux instance.aux --par params.par --unc instance-unc.mps \
    --algorithm CCG --separation KKT-BigM --bound-provider bounds.txt
```

For binary uncertainty, `--separation D-MILP --separation-type unified`
dualizes the unified feasibility and optimality separation LP. No commercial
solver is required.

```shell
idol_cl robust solve model.mps --aux instance.aux --par params.par --unc instance-unc.mps \
    --algorithm CCG --separation D-MILP --separation-type unified
```

**`SICG_Farkas`**, **`SICG_Dual`**, **`SICG_KKT_SOS1`** and **`SICG_KKT_BigM`** use
Benders cuts and an inner separation over pooled scenarios. All four enable
cut selection and pool expansion (the SICG-PECS configuration). The Farkas
and KKT outer separators match their corresponding `CCG_*` methods.

`D-MILP` dualizes the recourse LP in the outer separator and exactly
linearizes products of binary uncertainty variables and bounded dual variables.
Its bounds file must contain valid bounds for both generated separation models
unless `--complete-recourse` skips feasibility separation. Equality-row duals
need separate `@CTR_DUAL_LB` and `@CTR_DUAL_UB` entries.

```shell
idol_cl robust solve model.mps --aux instance.aux --par params.par --unc instance-unc.mps \
    --algorithm SICG --separation D-MILP --bound-provider bounds.txt
```

```shell
idol_cl robust solve model.mps --aux instance.aux --par params.par --unc instance-unc.mps \
    --algorithm SICG --separation D-MILP --separation-type unified
```

**`CCG_MibS`** hands the adversarial problem to MibS when \f$U\f$ has
general integer variables. Pass `--complete-recourse` when the
recourse is always feasible.

For `BBBB` with binary uncertainty, `--oracle dantzig-wolfe --iis` enables
adaptive IIS-selected centroid branching. The default without `--iis` uses
the centroid of all active cuts. IIS affects branching only, not bounds or
cuts; if the selected master solver has no IIS support, it falls back to
the all-cut centroid. Use `--default-method Gurobi` to compute IISs.

For binary first-stage decisions, `BBBB` also offers experimental multiway
branching. `meb` greedily chooses up to three fixings to exclude distinct
first-stage patterns from the active cuts; `mdb` chooses two variables that
separate those patterns. Both partition the whole binary domain, so patterns
missing from the cut pool remain covered. A CSV trace can be written for
comparing child bounds and solve times.

```shell
idol_cl robust solve model.mps --aux instance.aux --par params.par --unc instance-unc.mps \
    --algorithm BBBB --separation CVCCG --bbbb-branching meb \
    --bbbb-branch-diagnostics branches.csv
```

```shell
idol_cl robust solve model.mps --aux instance.aux --par params.par --unc instance-unc.mps \
    --algorithm CCG --separation MibS --complete-recourse
```

**`CCG_ALD`** solves the adversarial problem by the augmented Lagrangian dual method of Subramanyam (2022), with
the correction of Lefebvre and Subramanyam (2025), when \f$U\f$ is binary. The second stage may contain integer
variables. `CCG_ALD` is an alias for `CCG_ALD_Lazy`: the penalty is verified when separation finds no violated
scenario. `CCG_ALD_Systematic` verifies at each adversary solve, while `CCG_ALD_Deferred` postpones verification
until the CCG algorithm needs a certified upper bound. These three configurations preserve certified results.
The optional `--inexact on` setting uses the library's inexact master strategy with its default settings. Requires a
solver with SOS1 support; see \ref lib_bilevel_augmented_lagrangian.

```shell
idol_cl robust solve model.mps --aux instance.aux --par params.par --unc instance-unc.mps \
    --algorithm CCG --separation ALD --verification lazy
```

```shell
idol_cl robust solve model.mps --aux instance.aux --par params.par --unc instance-unc.mps \
    --algorithm CCG --separation ALD --verification deferred --inexact on
```

With a certified exact penalty, `ALD-BigM` bypasses penalty verification:

```shell
idol_cl robust solve model.mps --aux instance.aux --par params.par --unc instance-unc.mps \
    --algorithm CCG --separation ALD-BigM --rho 100
```

For continuous recourse with an uncertainty-independent recourse objective, the draft's `ALD-D` uses the dualized inner LP:

```shell
idol_cl robust solve model.mps --aux instance.aux --par params.par --unc instance-unc.mps \
    --algorithm CCG --separation ALD-D --rho 100 --complete-recourse
```

Continuous uncertainty can be kept continuous and separated after dualizing recourse:

```shell
idol_cl robust solve model.mps --aux instance.aux --par params.par --unc instance-unc.mps \
    --algorithm SICG --separation D-KKT-SOS1 --complete-recourse --heuristic on
```

The same critical-value oracle can be used inside CCG for complete recourse, integer first-stage decisions and no uncertain matrix coefficients:

```shell
idol_cl robust solve model.mps --aux instance.aux --par params.par --unc instance-unc.mps \
    --algorithm CCG --separation CVCCG --complete-recourse
```

\note No separation method certifies robustness from a heuristic
failure alone. `idol_cl` reports `Status: Optimal / Reason: Proved`
only when a separator exits with no violated scenario.

\section cli_robust_static_method Static Robust: `CG_Indicator`

For a static robust problem (no `.aux` file), `idol_cl` applies
`CG_Indicator`, a cutting-plane loop that enumerates extreme
scenarios. It handles both decision-independent and
decision-dependent uncertainty sets.

```shell
idol_cl robust solve model.mps --par params.par --unc uncertainty.mps \
    --method CG_Indicator
```

\section cli_robust_basics_next Next Steps

- \ref cli_milp_basics — the `.mps` and `.lp` file formats and the
  options shared by every `idol_cl` solve.
- \ref cli_bilevel_basics — the `.aux` file format, shared with the
  two-stage robust tutorial above.
