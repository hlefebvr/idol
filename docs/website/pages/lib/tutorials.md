\page lib_tutorials Tutorials for the C++ Library
\brief The available tutorials for the `idol` C++ library.

<span style="font-weight:500;">Mixed-Integer Optimization</span>

<div id="cards">
\card{lib_milp_basics||milp||Basics||Model a mixed-integer linear program and solve it with idol. Covers environments, models, variables, constraints, objectives, and the optimizer factory mechanism.}
\card{lib_milp_branch_and_bound||branch-and-bound||Branch-and-Bound||Solve a MILP with idol's native branch-and-bound: node optimizer, node-selection rule, branching rule, callbacks, cuts, heuristics, presolve, and custom node types.}
\card{lib_milp_branch_and_price||column-generation||Branch-and-Price||Solve a decomposable MILP by Dantzig-Wolfe column generation inside branch-and-bound.}
\card{lib_padm_nonlinear||padm||PADM for Nonlinear Problems||Decompose a nonlinear program into easier blocks and solve them in alternation with a penalty-driven feasibility correction (`idol::PADM`).}
</div>

<span style="font-weight:500;">Bilevel Optimization</span>

<div id="cards">
\card{lib_bilevel_linear||bilevel_kkt||Linear Bilevel Optimization||Solve an LP-LP bilevel program with `Bilevel::KKT` (SOS1 or big-M complementarities), `Bilevel::StrongDuality`, or `Bilevel::MinMax::Dualize`.}
\card{lib_bilevel_mixed_integer||bilevel||Mixed-Integer Bilevel Optimization||Solve a mixed-integer bilevel program with the MibS branch-and-cut backend through `Bilevel::MibS`.}
\card{lib_bilevel_augmented_lagrangian||ald-two-stage||Min-Max Problems with Binary Leaders via Augmented Lagrangian Dual and CCG||Solve zero-sum bilevel problems with binary leaders and a mixed-integer follower with `Bilevel::MinMax::AugmentedLagrangian`.}
\card{lib_padm_bilevel||padm-bilevel||PADM for Bilevel Problems||Solve a bilevel program by composing `Bilevel::StrongDuality` with PADM, keeping the dual-feasibility equation exact while the KKT bilinearity is penalised.}
</div>

<span style="font-weight:500;">Robust Optimization</span>

<div id="cards">
\card{lib_robust_ccg_basics||ccg-thin||CCG (1/4): Robust Facility Location, End to End||Model a two-stage robust MILP and solve it with column-and-constraint generation.}
\card{lib_robust_ccg_separation||second||CCG (2/4): Solving the Adversarial Problem||Choose a separator and a bilevel backend; configure the slack and dual bounds they require; use `UnifiedSeparation` (Ayoub & Poss).}
\card{lib_robust_ccg_master||ccg-thin||CCG (3/4): Solving the Master Problem Inexactly||Solve the master problem to a relative gap or within a time limit with valid lower bounds (Tsang, Shehadeh & Curtis).}
\card{lib_robust_ccg_scenarios||ccg-thin||CCG (4/4): Benders and Semi-Infinite Constraint Generation||Represent scenarios by Benders cuts: constraint generation and semi-infinite constraint generation with cut selection, pool expansion and mountain climbing (Flambard, Arslan & Detienne).}
</div>
