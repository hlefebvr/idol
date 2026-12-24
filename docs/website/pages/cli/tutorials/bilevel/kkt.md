\page cli_bilevel_kkt KKT-Based Single-Level Reformulation
\brief Solve a bilevel problem with a continuous lower level via its KKT reformulation.

\tableofcontents

The purpose of this page is to solve a bilevel program with a
continuous lower level by passing its KKT single-level reformulation to
a MILP or NLP solver.
idol provides three variants: a direct nonlinear formulation
(`KKT-NLP`), an SOS1 linearization (`KKT-SOS1`), and a big-M
linearization (`KKT-BigM`).

The running example is the Moore-Bard instance of
\ref cli_bilevel_basics with the integrality of its follower variable
\f$y\f$ relaxed. In the `.mps` file from that page, move the
`MARKER 'INTEND'` line to immediately before the first `y` entry in
`COLUMNS` and change `LI BND y 0` to `LO BND y 0` in `BOUNDS`.
Then save the result as `moore-and-bard-continuous.mps`.
This leaves \f$x\f$ integer and makes \f$y\f$ continuous. Use the same
`moore-and-bard.aux` file. KKT and strong-duality reformulations
require a continuous follower.

\section cli_bilevel_kkt_formulation The KKT Reformulation

Consider an LP-LP bilevel program

\f[
\begin{aligned}
\min_{x, y}\quad & c^\top x + d^\top y \\
\text{s.t.}\quad & A x + B y \ge a, \\
                 & y \in S(x),
\end{aligned}
\f]

where \f$S(x)\f$ is the set of optimal solutions of the
\f$x\f$-parameterised linear follower

\f[
\begin{aligned}
\min_{y}\quad & f^\top y \\
\text{s.t.}\quad & C x + D y \ge b.
\end{aligned}
\f]

Because the follower is linear, its KKT conditions are necessary and
sufficient. Replacing the bilevel constraint by those conditions yields
the single-level reformulation

\f[
\begin{aligned}
\min_{x, y, \lambda}\quad & c^\top x + d^\top y \\
\text{s.t.}\quad & A x + B y \ge a, \\
                 & C x + D y \ge b, \\
                 & D^\top \lambda = f, \\
                 & \lambda \ge 0, \\
                 & \lambda^\top (C x + D y - b) = 0.
\end{aligned}
\f]

The only nonlinearity is the complementarity constraint. The three
methods below differ in how they handle it.

\section cli_bilevel_kkt_nlp The NLP Variant

`--algorithm KKT-NLP` passes the reformulation to a nonlinear solver as
is. The attached solver must support nonlinear constraints.

```shell
idol_cl bilevel solve moore-and-bard-continuous.mps --aux moore-and-bard.aux \
    --algorithm KKT-NLP --nlp-solver SCIP
```

\section cli_bilevel_kkt_sos1 The SOS1 Variant

Introducing the slack \f$s = C x + D y - b \ge 0\f$, the complementarity
\f$\lambda^\top s = 0\f$ decomposes row-wise into the disjunctions
\f$\lambda_i = 0 \;\lor\; s_i = 0\f$, each encoded as an SOS1 pair
\f$\{\lambda_i, s_i\}\f$. The resulting formulation is

\f[
\begin{aligned}
\min_{x, y, \lambda, s}\quad & c^\top x + d^\top y \\
\text{s.t.}\quad & A x + B y \ge a, \\
                 & C x + D y - b = s, \\
                 & D^\top \lambda = f, \\
                 & \lambda,\, s \ge 0, \\
                 & \mathrm{SOS1}(\lambda_i, s_i), && i = 1, \dots, m_y.
\end{aligned}
\f]

`--algorithm KKT-SOS1` uses this formulation; the attached solver must
support SOS1 constraints, for example SCIP or Gurobi.

```shell
idol_cl bilevel solve moore-and-bard-continuous.mps --aux moore-and-bard.aux \
    --algorithm KKT-SOS1 --milp-solver SCIP
```

\section cli_bilevel_kkt_bigm The Big-M Variant

`--algorithm KKT-BigM` linearises each complementarity row with a binary
switch controlled by two big-M constants — one for the dual bound,
one for the slack bound. `--bound-provider` accepts a certified positive
uniform bound or a file with individual certified bounds. For example:

```shell
idol_cl bilevel solve moore-and-bard-continuous.mps --aux moore-and-bard.aux \
    --algorithm KKT-BigM --bound-provider bounds.txt
```

\subsection cli_bilevel_kkt_bigm_file The bounds file

Consider the toy follower

\f[
\begin{aligned}
\min_{y_1, y_2}\quad & y_1 + 2 y_2 \\
\text{s.t.}\quad & y_1 + y_2 \ge 1, && (\lambda \ge 0) \\
                 & y_1 \ge 0, && (\alpha \ge 0) \\
                 & y_2 \ge 0. && (\beta \ge 0)
\end{aligned}
\f]

Its dual variables admit the bounds
\f$0 \le \lambda \le 1,\; 0 \le \alpha \le 1,\; 0 \le \beta \le 2\f$,
and its primal slacks admit
\f$0 \le y_1 + y_2 - 1 \le 2,\; 0 \le y_1 \le 1,\; 0 \le y_2 \le 2\f$.
The corresponding bounds file is

```text
@CTR_DUAL
c1 1
@CTR_PRIMAL
c1 2
@LB_DUAL
y1 1
y2 2
@LB_PRIMAL
@UB_DUAL
@UB_PRIMAL
y1 1
y2 2
```

The supported tags are:

| Tag           | Role                                                                                                 |
|---------------|------------------------------------------------------------------------------------------------------|
| `@CTR_DUAL`   | Bound on the dual variable of a (primal) constraint                                                  |
| `@CTR_DUAL_LB` | Lower bound on a constraint dual (needed for a free equality-row dual) |
| `@CTR_DUAL_UB` | Upper bound on a constraint dual (needed for a free equality-row dual) |
| `@CTR_PRIMAL` | Bound on the slack of a (primal) constraint                                                          |
| `@LB_DUAL`    | Bound on the dual variable of the lower-bound constraint of a variable                               |
| `@LB_PRIMAL`  | Lower bound of a variable (optional when it is already in the model)                                 |
| `@UB_DUAL`    | Bound on the dual variable of the upper-bound constraint of a variable                               |
| `@UB_PRIMAL`  | Upper bound of a variable (optional when it is already in the model)                                 |

Each non-empty line inside a section has the form
`<NAME> <VALUE>` where `<NAME>` is a constraint (in `@CTR_*` sections)
or variable (in `@LB_*` and `@UB_*` sections) name from the
deterministic model, and `<VALUE>` is the bound used by the big-M
linearisation. A section may be empty if no bound of that type is
provided.

\subsection cli_bilevel_kkt_bigm_reference Dual variable bounds — reference

For a general follower with mixed row senses and variable bounds,

\f[
\begin{aligned}
\min_y\quad & f^\top y \\
\text{s.t.}\quad & C^= x + D^= y = b^=, && (\lambda^= \in \mathbb{R}^{m_=}) \\
                 & C^\le x + D^\le y \le b^\le, && (\lambda^\le \in \mathbb{R}^{m_\le}_{\le 0}) \\
                 & C^\ge x + D^\ge y \ge b^\ge, && (\lambda^\ge \in \mathbb{R}^{m_\ge}_{\ge 0}) \\
                 & y \le y^\le, && (\pi^\le \in \mathbb{R}^{n}_{\le 0}) \\
                 & y \ge y^\ge, && (\pi^\ge \in \mathbb{R}^{n}_{\ge 0})
\end{aligned}
\f]

the dual reads

\f[
\begin{aligned}
\max_{\lambda^=,\, \lambda^\ge,\, \lambda^\le,\, \pi^\le,\, \pi^\ge}\quad &
    (b^= - C^= x)^\top \lambda^=
    + (b^\le - C^\le x)^\top \lambda^\le
    + (b^\ge - C^\ge x)^\top \lambda^\ge
    + (y^\le)^\top \pi^\le
    + (y^\ge)^\top \pi^\ge \\
\text{s.t.}\quad & (D^=)^\top \lambda^= + (D^\le)^\top \lambda^\le + (D^\ge)^\top \lambda^\ge
                   + \pi^\le + \pi^\ge = f, \\
                 & \lambda^\le \le 0,\;\lambda^\ge \ge 0,\;\pi^\le \le 0,\;\pi^\ge \ge 0,
\end{aligned}
\f]

and the row-wise linearised complementarities are

\f[
\begin{aligned}
    & M_i^\le\, u_i^\le \le \lambda_i^\le \le 0,
      \;\; N_i^\le (1 - u_i^\le) \le (C^\le x + D^\le y - b^\le)_i \le 0,
      && i = 1, \dots, m_\le, \\
    & M_i^\ge\, u_i^\ge \ge \lambda_i^\ge \ge 0,
      \;\; N_i^\ge (1 - u_i^\ge) \ge (C^\ge x + D^\ge y - b^\ge)_i \ge 0,
      && i = 1, \dots, m_\ge, \\
    & O_j^\le\, v_j^\le \le \pi_j^\le \le 0,
      \;\; P_j^\le (1 - v_j^\le) \le (y - y^\le)_j \le 0,
      && j = 1, \dots, n, \\
    & O_j^\ge\, v_j^\ge \ge \pi_j^\ge \ge 0,
      \;\; P_j^\ge (1 - v_j^\ge) \ge (y - y^\ge)_j \ge 0,
      && j = 1, \dots, n, \\
    & u^\le \in \{0, 1\}^{m_\le},\;
      u^\ge \in \{0, 1\}^{m_\ge},\;
      v^\le \in \{0, 1\}^{n},\;
      v^\ge \in \{0, 1\}^{n}.
\end{aligned}
\f]

Each inequality row needs one bound on the dual variable
(\f$M^\le, M^\ge\f$) and one on the slack (\f$N^\le, N^\ge\f$). For
less-or-equal rows the big-M values are non-positive; for
greater-or-equal rows they are non-negative.

The bound duals \f$\pi^\le_j, \pi^\ge_j\f$ are bounded by `@UB_DUAL` and
`@LB_DUAL` whatever the form of the reformulation. When \f$y_j\f$ has a
single finite bound, its dual constraint determines the bound dual: it is
the reduced cost
\f$f_j - \big((D^=)^\top \lambda^= + (D^\le)^\top \lambda^\le + (D^\ge)^\top \lambda^\ge\big)_j\f$.
`KKT-BigM` then writes the dual constraint as an inequality and the
complementarity rows on this expression, with no variable for
\f$\pi_j\f$; the bound given for \f$\pi_j\f$ is a bound on this reduced cost.

\section cli_bilevel_kkt_milp Changing the Underlying MILP Solver

`--milp-solver` selects the solver for a MILP reformulation. `--solver`
is the fallback when no class-specific solver is given:

```shell
idol_cl bilevel solve moore-and-bard-continuous.mps --aux moore-and-bard.aux \
    --algorithm KKT-BigM --bound-provider bounds.txt --milp-solver GLPK
```

\section cli_bilevel_kkt_kleinert Disabling the Kleinert et al. Valid Inequality

When every upper-level variable is bounded, the KKT single-level
reformulation includes the primal-dual valid inequality of
<a href="https://doi.org/10.1007/s11590-020-01660-6" target="_blank">Kleinert et al. (2020)</a>

\f[
f^\top y \le \lambda^\top (b - C^- x),
\f]

with \f$C^-_i \ge \min\{\, C_i x \,:\, x \in [\, x^\ge, x^\le \,] \,\}\f$
for all \f$i\f$. The cut is on by default and is disabled with
`--no-kleinert-vi`:

```shell
idol_cl bilevel solve moore-and-bard-continuous.mps --aux moore-and-bard.aux \
    --algorithm KKT-SOS1 --no-kleinert-vi
```

\section cli_bilevel_kkt_next Next Steps

- \ref cli_bilevel_basics — the input files and the generic
  `idol_cl bilevel solve` command.
- \ref cli_bilevel_mibs — solve mixed-integer bilevel programs with
  the MibS branch-and-cut backend.
