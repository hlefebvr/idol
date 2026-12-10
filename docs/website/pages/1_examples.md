\page examples Examples
\brief A collection of complete, runnable examples that get you started with idol.

<div id="cards">
    <div class="card" onclick="window.location = 'examples_mixed_integer.html';">
        <a href="examples_mixed_integer.html">
            Mixed-Integer Optimization
        </a>
        <div class="frame">
            <img src="milp.png">
        </div>
        Solve MILPs by calling an external solver (Gurobi, HiGHS, GLPK, CPLEX) or by writing your own branch-and-bound.
    </div>
    <div class="card" onclick="window.location = 'examples_bilevel.html';">
        <a href="examples_bilevel.html">
            Bilevel Optimization
        </a>
        <div class="frame">
            <img src="bilevel.png">
        </div>
        Solve bilevel programs by KKT reformulation or by handing them to MibS.
    </div>
    <div class="card" onclick="window.location = 'examples_robust.html';">
        <a href="examples_robust.html">
            Robust Optimization
        </a>
        <div class="frame">
            <img src="robust.png" />
        </div>
        Solve uncertain programs by dualization or by column-and-constraint generation.
    </div>
    <div class="card" onclick="window.location = 'examples_mixed_integer.html#examples_mixed_integer_branch_and_price';">
        <a href="examples_mixed_integer.html#examples_mixed_integer_branch_and_price">
            Branch-and-Price
        </a>
        <div class="frame">
            <img src="column-generation.png">
        </div>
        Solve large-scale MILPs by Dantzig-Wolfe column generation inside branch-and-bound.
    </div>
</div>
