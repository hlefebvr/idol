\page cli_bilevel_basics Basics
\brief Solve a bilevel program from the command line with `idol_cl`.

\tableofcontents

The purpose of this page is to solve a mixed-integer bilevel program
from the command line with `idol_cl`.
It describes the two input files (a `.mps` or `.lp` for the
single-level relaxation and a `.aux` for the lower-level structure),
the `idol_cl bilevel solve`, `list`, and `show` commands, and
the optimistic and pessimistic solve modes.

The KKT and MibS backends are documented separately on
\ref cli_bilevel_kkt and \ref cli_bilevel_mibs.

\section cli_bilevel_basics_problem A First Bilevel Problem

Consider the mixed-integer bilevel program

\f[
\begin{aligned}
\min_{x, y}\quad & -x - 10 y \\
\text{s.t.}\quad & y \in \arg\min_{z}\;\Big\{\, z \;:\;
            -25 x + 20 z \le 30,\;
            x + 2 z \le 10,\;
            2 x - z \le 15,\;
            2 x + 10 z \ge 15,\;
            z \in \mathbb{Z}_{\ge 0} \,\Big\}, \\
                 & x \in \mathbb{Z}_{\ge 0}.
\end{aligned}
\f]

This is the instance of
<a href="https://doi.org/10.1287/opre.38.5.911" target="_blank">Moore and Bard (1990)</a>.
Its optimum is \f$(x^\star, y^\star) = (2, 2)\f$ with value \f$-22\f$.

\section cli_bilevel_basics_files The input files

`idol_cl` uses the file format of the
<a href="https://github.com/coin-or/MibS" target="_blank">MibS solver</a>:
a `.mps` or `.lp` file that stores the single-level relaxation and a
`.aux` file that identifies the lower-level variables, constraints and
objective. Without the `.aux` file, the model is interpreted as a
standard single-level MILP.

\subsection cli_bilevel_basics_mps The single-level relaxation

The `.mps` file stores the model with every variable and constraint
treated as if they were upper-level. For the Moore-Bard instance:

```text
NAME moore-and-bard
ROWS
 N  OBJ
 L  c_2
 L  c_3
 L  c_4
 G  c_5
COLUMNS
    __constant OBJ        1
    MARKER    'MARKER'                 'INTORG'
    x          OBJ        -1
    x          c_5        2
    x          c_4        2
    x          c_3        1
    x          c_2        -25
    y          OBJ        -10
    y          c_5        10
    y          c_4        -1
    y          c_3        2
    y          c_2        20
    MARKER    'MARKER'                 'INTEND'
RHS
    RHS       c_2        30
    RHS       c_3        10
    RHS       c_4        15
    RHS       c_5        15
BOUNDS
 FX BND       __constant 0
 LI BND       x          0
 LI BND       y          0
ENDATA
```

\subsection cli_bilevel_basics_aux The `.aux` file

The `.aux` file is plain text composed of sections, each identified by
a keyword starting with `@`. For the Moore-Bard instance:

```text
@NUMVARS
1
@NUMCONSTRS
4
@VARSBEGIN
y	1
@VARSEND
@CONSTRSBEGIN
c_2
c_3
c_4
c_5
@CONSTRSEND
@NAME
moore-and-bard
@MPS
moore-and-bard.mps
```

The supported tags are:

| Tag             | Meaning                                                                              |
|-----------------|--------------------------------------------------------------------------------------|
| `@NUMVARS`      | Next line: number of lower-level variables                                           |
| `@NUMCONSTRS`   | Next line: number of lower-level constraints                                         |
| `@VARSBEGIN` / `@VARSEND`     | Delimits the lower-level variables, each followed by its objective coefficient |
| `@CONSTRSBEGIN` / `@CONSTRSEND` | Delimits the names of the lower-level constraints                   |
| `@NAME`         | Next line: instance name (optional)                                                  |
| `@MPS`, `@LP`   | Next line: companion model filename (ignored to avoid path corruption; the model file must be passed on the command line) |

Any variable or constraint not listed is implicitly upper-level.
Bounds on lower-level variables are always treated as lower-level
constraints.

Further references:
<a href="https://coin-or.github.io/MibS/input.html" target="_blank">MibS input documentation</a>
and
<a href="https://bobilib.org/" target="_blank">BOBILib</a>, the
mixed-integer bilevel instance library that uses this format.

\section cli_bilevel_basics_solve Solving the Problem

With the two files `moore-and-bard.mps` and `moore-and-bard.aux`, use
MibS because the follower variable is integer:

```shell
idol_cl bilevel solve moore-and-bard.mps --aux moore-and-bard.aux \
    --algorithm MibS
```

The result summary includes:

```text
Status: Optimal
Reason: Proved
Best Obj.: -22
Best Bound: -22
```

\subsection cli_bilevel_basics_list Listing algorithms and inspecting the problem

`idol_cl bilevel list` prints the algorithm names. To inspect the
leader and follower variable types, linking structure, applicable
algorithms, and default choice, use `show`:

```shell
idol_cl bilevel list moore-and-bard.mps --aux moore-and-bard.aux
idol_cl bilevel show moore-and-bard.mps --aux moore-and-bard.aux
```

\subsection cli_bilevel_basics_method Choosing an algorithm and solver

Pass `--algorithm` to select a bilevel algorithm. `--solver` supplies a
fallback for idol's child models; `--lp-solver`, `--milp-solver` and
`--nlp-solver` override it by model type. MibS uses `--milp-solver` for
its feasibility checker:

```shell
idol_cl bilevel solve moore-and-bard.mps --aux moore-and-bard.aux \
    --algorithm MibS --milp-solver HiGHS
```

Here MibS uses HiGHS for its MILP feasibility checker. The MibS engine
itself is selected by `--algorithm MibS`.

\subsection cli_bilevel_basics_pessimistic Pessimistic solve

When the bilevel program has **no coupling constraints**, the
pessimistic version is obtained by appending `--pessimistic`. The
relaxation-and-correction scheme of
<a href="https://doi.org/10.1287/ijoc.2019.0927" target="_blank">Zeng (2020)</a>
is applied:

```shell
idol_cl bilevel solve moore-and-bard.mps --aux moore-and-bard.aux \
    --algorithm MibS --pessimistic
```

\section cli_bilevel_basics_next Next Steps

- \ref cli_bilevel_kkt — solve with a KKT reformulation (SOS1 or
  big-M complementarity).
- \ref cli_bilevel_mibs — solve with the MibS branch-and-cut backend.
