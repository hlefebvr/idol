\page cli_tutorials Tutorials for the Command Line Interface
\brief The available tutorials for the `idol_cl` tool.

The tutorials are organized by problem type. For the full option
listing, see the \ref cli_reference.

<span style="font-weight:500;">Mixed-Integer Optimization</span>

<div id="cards">
\card{cli_milp_basics||milp||Basics||Solve a MILP from the command line with `idol_cl`: `.lp` / `.mps` input, `idol_cl milp solve`, method selection, time and thread limits, saving the incumbent.}
</div>

<span style="font-weight:500;">Bilevel Optimization</span>

<div id="cards">
\card{cli_bilevel_basics||bilevel||Basics||Solve a bilevel program from the command line: `.mps` single-level relaxation and `.aux` lower-level structure, `idol_cl bilevel solve`, optimistic and pessimistic modes.}
\card{cli_bilevel_kkt||bilevel_kkt||KKT Reformulation||Solve a bilevel program with a continuous lower level via its KKT single-level reformulation: `KKT_NLP`, `KKT_SOS1`, `KKT_BigM`, and the dual-bound reference.}
\card{cli_bilevel_mibs||bilevel_integer||MibS||Solve a mixed-integer bilevel program with the MibS branch-and-cut backend through `--method MibS`.}
</div>

<span style="font-weight:500;">Robust Optimization</span>

<div id="cards">
\card{cli_robust_basics||robust||Basics||Solve a static or two-stage robust program from the command line: `.mps`, `.par`, and `.aux` files; `CG_Indicator` for static; `CCG_KKT_SOS1`, `CCG_Farkas`, `CCG_MibS`, `CCG_ALD` for two-stage.}
</div>
