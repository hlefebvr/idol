\page cli_bilevel_mibs Solving with MibS
\brief Solve a mixed-integer bilevel program with the MibS branch-and-cut backend.

\tableofcontents

The purpose of this page is to solve a bilevel program whose follower
has integer variables by passing it to the MibS branch-and-cut backend
through `--algorithm MibS`.

For a continuous lower level, the KKT reformulations are usually
cheaper; see \ref cli_bilevel_kkt.

\note MibS must be compiled into `idol_cl`. It is included
automatically with the \ref automated_install "automated installation
script" and with the package-manager installs. For a from-source
build, see \ref solver_config_mibs.

\section cli_bilevel_mibs_example Solving the Moore-Bard Instance

The Moore-Bard instance of \ref cli_bilevel_basics
(`moore-and-bard.mps`, `moore-and-bard.aux`) has an integer follower
variable \f$y\f$, so MibS applies.

The figure below shows the follower's integer best response
\f$y^\star(x)\f$ for each leader choice \f$x\f$ and the leader optimum
at \f$(x^\star, y^\star) = (2, 2)\f$.

<div style="text-align:center;margin:1.5em 0;">
<img src="bilevel_integer.png" alt="Integer bilevel best-response" style="max-width:380px;">
</div>

```shell
idol_cl bilevel solve moore-and-bard.mps --aux moore-and-bard.aux --algorithm MibS
```

The result summary includes:

```text
Status: Optimal
Reason: Proved
Best Obj.: -22
Best Bound: -22
```

\section cli_bilevel_mibs_vs_kkt When to Use MibS

|                       | MibS            | KKT (SOS1 / BigM)         |
|:----------------------|:----------------|:--------------------------|
| Follower variables    | **Integer**     | Continuous                |
| Underlying solver     | MibS (shipped)  | Any MILP solver           |
| Global optimality     | Yes             | Yes (given valid big-M)   |

`idol_cl bilevel list` prints the algorithm names; `show` reports which
algorithms apply to an instance:

```shell
idol_cl bilevel list moore-and-bard.mps --aux moore-and-bard.aux
idol_cl bilevel show moore-and-bard.mps --aux moore-and-bard.aux
```

\section cli_bilevel_mibs_next Next Steps

- \ref cli_bilevel_basics — the input files and the generic
  `idol_cl bilevel solve` command.
- \ref cli_bilevel_kkt — the KKT single-level reformulation variants
  for a continuous follower.
