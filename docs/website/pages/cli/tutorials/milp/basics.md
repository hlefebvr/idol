\page cli_milp_basics Basics
\brief Solve a mixed-integer linear program from the command line with `idol_cl`.

\tableofcontents

The purpose of this page is to solve a mixed-integer linear program
(MILP) from the command line with `idol_cl`, read the output, and save
the solution to a file.
It describes the `.lp` and `.mps` input formats, the `idol_cl milp
solve` and `idol_cl milp list` commands, and the options shared by
every MILP solve.

For solver installation and environment variables, see
\ref solver_configuration.

\section cli_milp_basics_problem A First MILP

Consider the integer program

\f[
\begin{aligned}
\min_{x,y}\quad & 3x + 4y \\
\text{s.t.}\quad & 2x +   y \ge 5, \\
                 &  x + 2 y \ge 6, \\
                 & x, y \in \mathbb{Z}_{\ge 0}.
\end{aligned}
\f]

The unique optimum is \f$(x^\star, y^\star) = (2, 2)\f$ with value
\f$14\f$.

\section cli_milp_basics_file The input file

`idol_cl` accepts `.lp` and `.mps` files — the standard formats used
by Gurobi, Cplex, GLPK, and HiGHS. In most cases, the file is parsed
by the underlying solver. The syntax is documented on the
<a href="https://www.ibm.com/docs/en/icos/22.1.2?topic=cplex-lp-file-format-algebraic-representation" target="_blank">IBM `.lp` page</a>
and the <a href="https://lpsolve.sourceforge.net/5.5/mps-format.htm" target="_blank">lpsolve `.mps` page</a>.

The example above saved as `model.lp`:

```text
Minimize
 obj: 3 x + 4 y

Subject To
 c1: 2 x + y >= 5
 c2: x + 2 y >= 6

Bounds
 x >= 0
 y >= 0

Generals
 x
 y

End
```

The equivalent `.mps` file:

```text
NAME          example
ROWS
 N  obj
 G  c1
 G  c2
COLUMNS
    MARKER    'MARKER'    'INTORG'
    x         obj         3
    x         c1          2
    x         c2          1
    y         obj         4
    y         c1          1
    y         c2          2
    MARKER    'MARKER'    'INTEND'
RHS
    rhs       c1          5
    rhs       c2          6
BOUNDS
 LO bnd       x           0
 LO bnd       y           0
ENDATA
```

The `MARKER 'INTORG'` / `MARKER 'INTEND'` lines delimit the block of
integer variables; without them every variable is treated as
continuous.

\section cli_milp_basics_solve Solving the MILP

To solve the model, run

```shell
idol_cl milp solve model.lp
```

`idol_cl` selects a suitable solver automatically. To select one
explicitly and attach a time limit, use the `--solver` and
`--time-limit` flags:

```shell
idol_cl milp solve model.lp --solver GLPK --time-limit 3600
```

The expected output:

```text
╔════════════════════════════════════════╗
║               idol 0.10.3              ║
║    A C++ Framework for Optimization    ║
║         by Henri Lefebvre, 2026        ║
║     https://henrilefebvre.com/idol     ║
╚════════════════════════════════════════╝
-- No configuration file loaded.
-- No time limit was configured (use --time-limit to configure).
-- Using up to 1 threads (use --thread-limit to configure).
-- Problem type is MILP.
...
Status: Optimal
Reason: Proved
Objective value: 14
x = 2
y = 2
```

\subsection cli_milp_basics_list Listing applicable methods

`idol_cl milp list` reports every method applicable to the input
model, together with the assumptions each method relies on:

```shell
idol_cl milp list model.lp
```

Sampled output:

```text
Applicable Methods
Gurobi
Description: Gurobi Optimizer [https://www.gurobi.com/]
Required Assumptions:
 ✓ Requires Gurobi to be installed.

GLPK
Description: GLPK (GNU Linear Programming Kit) [https://www.gnu.org/software/glpk/]
Required Assumptions:
 ✓ Requires GLPK to be installed.
 ✓ Requires no SOS-type constraints.
 ✓ Requires no quadratic constraints.
 ✓ Requires a linear objective function.

HiGHS
Description: High Performance Software for Linear Optimization [https://highs.dev/]
Required Assumptions:
 ✓ Requires HiGHS to be installed.
 ✓ Requires no SOS-type constraints.
 ✓ Requires no quadratic constraints.
 ✓ Requires a linear objective function.
```

\subsection cli_milp_basics_save Saving the solution

`--save-primal path/to/out.sol` writes the incumbent to a `.sol` file
after the solve:

```shell
idol_cl milp solve model.lp --solver GLPK --save-primal solution.sol
```

The file contains the objective value as a comment followed by one
variable-value pair per line.

\section cli_milp_basics_options Common Options

The flags below apply to every `idol_cl milp solve` command.

| Option | Role | Example |
|:-------|:-----|:--------|
| `--solver`           | General solver fallback | `--solver HiGHS`         |
| `--lp-solver`, `--milp-solver`, `--nlp-solver` | Override the fallback by model type | `--milp-solver SCIP` |
| `--time-limit`       | Wall-clock limit, in seconds                        | `--time-limit 300`       |
| `--thread-limit`     | Thread-count limit                                  | `--thread-limit 4`       |
| `--tol-feasibility`  | Feasibility tolerance                               | `--tol-feasibility 1e-6` |
| `--save-primal`      | Write the incumbent to a `.sol` file                | `--save-primal out.sol`  |
| `--csv-report`       | Also print a one-line CSV summary                   | `--csv-report`           |

Options can also be stored in an `.ini` file and loaded with
`--config`:

```ini
method = HiGHS
time-limit = 600
thread-limit = 2
```

```shell
idol_cl milp solve model.lp --config settings.ini
```

\section cli_milp_basics_next Next Steps

- \ref cli_bilevel_basics — solve a bilevel program from the command
  line.
- \ref cli_robust_basics — solve a two-stage robust problem from the
  command line.
