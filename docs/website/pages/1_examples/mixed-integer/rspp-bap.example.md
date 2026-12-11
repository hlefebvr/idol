\page example_mixed_integer_rspp_bap rspp-bap
\brief Solves the resource constrained shortest path problem with idol's branch-and-price algorithm on its Dantzig-Wolfe reformulation using the Boost graph Dijkstra algorithm for the subproblem.


Resource-constrained shortest path problem (RSPP)
======================

Given a graph \f$G = (V, A)\f$ where \f$V\f$ is a set of nodes and \f$A\f$ is a set of arcs,
the RSPP can be modeled as
\f[
\begin{align}
\min_x \quad & \sum_{(i,j)\in A} c_{ij} x_{ij} \\
\text{s.t.}\quad
& \sum_{j:(i,j)\in A} x_{ij} - \sum_{j:(j,i)\in A} x_{ji}
=
\begin{cases}
1 & i = s, \\
-1 & i = t, \\
0 & \text{otherwise},
\end{cases}
\quad \text{for all } i \in V, \\
& \sum_{(i,j)\in A} r_{ij} x_{ij} \le C, \\
& x_{ij} \in \{0,1\}, \quad \text{for all } (i,j)\in A.
\end{align}
\f]

Here, \f$c_{ij} > 0\f$ denotes the travel cost of arc \f$(i,j)\in A\f$, \f$r_{ij} > 0\f$ its
capacity consumption while \f$C\f$ denotes the maximum resource consumption of a
path. The binary variable \f$x_{ij}\f$ equals \f$1\f$ if and only if arc \f$(i,j)\in A\f$ is
part of the path. The goal is to minimize the overall cost of a path.


Branch-and-Price algorithm
======================

Let \f$\Omega\f$ be the set of all feasible paths connecting source \f$s\f$ to sink \f$t\f$ in graph \f$G\f$ that satisfy the flow conservation constraints. 
For each path \f$p \in \Omega\f$, we define

* \f$c_p = \sum_{(i,j) \in p} c_{ij}\f$ the total cost of path \f$p\f$,
* \f$r_p = \sum_{(i,j) \in p} r_{ij}\f$ the total resource consumption of path \f$p\f$.

We introduce a binary decision variable \f$\lambda_p\f$ for each path \f$p \in \Omega\f$, where \f$\lambda_p = 1\f$ if path \f$p\f$ is selected, and \f$0\f$ otherwise. 
The relationship with the original arc variables is given by \f$x_{ij} = \sum_{p \in \Omega} \delta_{ij}^p \lambda_p\f$, where \f$\delta_{ij}^p = 1\f$ if arc \f$(i,j)\f$ belongs to path \f$p\f$, and \f$0\f$ otherwise.

The Master Problem
----------------------

By replacing the original arc variables with path variables, the master problem is formulated as:

\f[
\begin{align}
\min_{\lambda} \quad & \sum_{p \in \Omega} c_p \lambda_p \\
\text{s.t.} \quad
& \sum_{p \in \Omega} r_p \lambda_p \le C, \quad && (\mu \le 0)  \\
& \sum_{p \in \Omega} \lambda_p = 1, \quad && (\pi) \\
& \lambda_p \in \{0,1\} \quad \forall p \in \Omega,
\end{align}
\f]

in which \f$\mu\f$ is the dual variable associated with the resource constraint and \f$\pi\f$ is the dual variable associated with the convexity constraint.

Pricing Subproblem
----------------------

Since the set \f$\Omega\f$ is exponentially large, a restricted master problem (RMP) is solved over a subset of paths \f$\bar{\Omega} \subset \Omega\f$. 
A path with a negative reduced cost indicates that it can improve the current solution.

The reduced cost \f$\bar{c}_p\f$ of a path \f$p\f$ is expressed using the optimal dual variables \f$\mu\f$ and \f$\pi\f$ from the RMP as
\f[
\bar{c}_p = c_p - \mu r_p - \pi.
\f]

Expressing \f$c_p\f$ and \f$r_p\f$ back in terms of the original arcs, we obtain
\f[
\bar{c}_p = \sum_{(i,j) \in p} (c_{ij} - \mu r_{ij}) - \pi.
\f]

The pricing subproblem aims to find a path \f$p \in \Omega\f$ that minimizes this reduced cost. Dropping the constant \f$\pi\f$, the optimization subproblem becomes
\f[
\min_{p \in \Omega} \sum_{(i,j) \in p} (c_{ij} - \mu r_{ij}).
\f]

Therefore, the pricing subproblem reduces to a standard shortest path problem on graph \f$G\f$ from \f$s\f$ to \f$t\f$ with modified arc weights.
In this example, the subproblem will be solved using the Dijkstra's algorithm from Boost Graph library.

Graph definition
======================

We consider a simple instance defined on a directed graph \f$G = (V, A)\f$.

```dot
digraph G {
rankdir=LR;
node [shape=circle];

    s -> A [label="c=2, r=4"];
    s -> B [label="c=3, r=2"];
    A -> t [label="c=2, r=3"];
    B -> t [label="c=2, r=2"];
    A -> B [label="c=1, r=2"];
    B -> A [label="c=1, r=2"];
}
```

The node set is given by
\f[
V = \{s, A, B, t\}
\f]

and the arc set is
\f[
A = \{(s,A), (s,B), (A,t), (B,t), (A,B), (B,A)\}.
\f]

Each arc \f$(i,j) \in A\f$ is associated with a cost \f$c_{ij}\f$ and a resource consumption \f$r_{ij}\f$:

| Arc \f$(i,j)\f$ | Cost \f$c_{ij}\f$ | Resource \f$r_{ij}\f$ |
|:---------------:|:-----------------:|:---------------------:|
|   \f$(s,A)\f$   |         2         |           4           |
|   \f$(s,B)\f$   |         3         |           2           |
|   \f$(A,t)\f$   |         2         |           3           |
|   \f$(B,t)\f$   |         2         |           2           |
|   \f$(A,B)\f$   |         1         |           2           |
|   \f$(B,A)\f$   |         1         |           2           |

The resource capacity is \f$C = 6\f$.


Implementation in idol
======================

\include ../examples/mixed-integer/rspp-bap.example.cpp
