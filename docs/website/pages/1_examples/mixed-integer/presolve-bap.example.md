\page example_mixed_integer_presolve_bap Custom pricing with presolve
\brief Shows how a custom branch-and-price pricer uses presolve metadata to recover original coordinates.

This example has one branch-and-price solve. Its `LambdaOptimizer` receives a pricing model changed by presolve,
solves an equivalent model in original coordinates with CPLEX, and returns a point in the pricing model's coordinates.

Original model
==============

Let \f$x\f$ be a continuous production level. We solve

\f[
    \begin{aligned}
        \min_x \quad & -8x \\
        \text{s.t.} \quad & x \le 2, \\
                          & 0 \le x \le 4.
    \end{aligned}
\f]

The capacity row is tighter than the variable bound, so the custom pricer must reconstruct that row. The
optimal production level is \f$x=2\f$, with objective \f$-16\f$.

Decomposition
=============

The production variable and capacity row belong to one Dantzig--Wolfe subproblem. Its feasible set is
\f$X=\{x:0\le x\le4,\ x\le2\}\f$. The restricted master uses columns \f$v\in X\f$ and convexity weights:

\f[
    \min_{\lambda\ge0}\ \sum_{v\in V}(-8v)\lambda_v
    \qquad\text{s.t.}\qquad \sum_{v\in V}\lambda_v=1.
\f]

Here \f$V\f$ is the set of columns generated so far. GLPK solves this master. The custom pricer finds another
feasible production level when column generation requests one. If \f$\sigma\f$ is the dual multiplier of the
convexity equation, the original-coordinate pricing problem is

\f[
    \min_{x\in X}\ (-8x-\sigma).
\f]

The constant \f$-\sigma\f$ changes the reduced cost, but not the minimizing production level.

Pricing with presolve
=====================

Before decomposition, `StandardScaling` changes the continuous variable to \f$z\f$, with \f$x=Dz\f$ and
\f$D>0\f$. Row scaling is disabled in this example. Thus the scaled pricing problem has the form

\f[
    \min_{z}\ (-8Dz-\sigma)
    \qquad\text{s.t.}\qquad Dz\le2,\quad 0\le Dz\le4.
\f]

More generally, if the current pricing model has objective coefficient
\f$\widetilde c\f$, row coefficient \f$\widetilde a\f$, and bounds \f$[\widetilde\ell,\widetilde u]\f$,
the custom pricer reconstructs

\f[
    c=\widetilde c/D,\qquad
    a=\widetilde a/D,\qquad
    [\ell,u]=[D\widetilde\ell,D\widetilde u].
\f]

The `LambdaOptimizer` reads the *current* pricing objective, bounds, and rows on every call. It obtains \f$D\f$
from `StandardScaling::Info`, builds the equivalent original-coordinate pricing model, and solves it with CPLEX.
Thus any pricing objective updates are included in the reconstructed model. Infinite bounds remain infinite rather
than being multiplied by the scale factor.

CPLEX returns \f$x^*\f$. Column generation expects a point for its scaled pricing model, so the pricer submits
\f$z^*=x^*/D\f$. It evaluates that point with the current pricing objective to report the correct value, including
any objective constant. The same conversion is applied to every variable and linear row in the pricing model.
The pricer reports `Optimal` and an exact objective bound only after CPLEX proves the reconstructed LP optimal;
otherwise it raises an exception. The example uses continuous pricing, so this LP requirement is explicit.

The final solution is reported for the original model: objective \f$-16\f$ and production \f$2\f$.

See \ref lib_milp_bnb_presolve_custom_pricing for the general coordinate convention.

\include ../examples/mixed-integer/presolve-bap.example.cpp
