\mainpage Home

<div id="welcome">
    <span>
        <span style="display:block;line-height: 3.5em">
            <span class="primary" style="font-size:2.5em;color:#2f42ff;font-weight:700;">
                Solve optimization problems
            </span><br />
            <span class="secondary">
                and build custom algorithms
            </span>
        </span>
        <span style="display: block; padding-top: 30px; line-height:1.4; font-size: 1.1em;font-weight: 500">
            Use the <span class="highlight">command-line interface</span> to solve mixed-integer, bilevel and robust optimization problems.
            Use the <span class="highlight">C++ library</span> to build and compose custom algorithms — mixing solvers and techniques freely.
        </span>
        <span style="display:block;padding-top: 30px;padding-bottom: 5px;">
            <a href="cli_tutorials.html" class="my-button">
                Get started with the CLI
            </a>
            <a href="lib_tutorials.html" class="my-button-secondary">
                C++ Library
            </a>
        </span>
        <span class="solver-compat">
            <span class="solver-badge">Gurobi</span>
            <span class="solver-badge">CPLEX</span>
            <span class="solver-badge">HiGHS</span>
            <span class="solver-badge">GLPK</span>
            <span class="solver-badge">CBC</span>
            <span class="solver-badge">MibS</span>
            <span class="solver-badge">JuMP</span>
        </span>
    </span>
    <span>
        <span style="display: block; padding-right: 20px;margin-top:15%;" class="fragment" id="cli">
<!--
```shell 
idol_cl bilevel solve model.mps \ 
    --aux follower.aux \
    --algorithm KKT-SOS1 \
    --time-limit 300
```
-->
        </span>
    </span>
</div>

<div class="section-label">Browse per problem type</div>

<div id="cards">
    <div class="card" onclick="window.location = 'examples_mixed_integer.html';">
        <a href="examples_mixed_integer.html">
            Mixed-Integer Optimization
        </a>
        <div class="frame">
            <img src="milp.png"/>
        </div>
        Interface with solvers like Gurobi and HiGHS, or write your own branch-and-bound algorithm.
    </div>
    <div class="card" onclick="window.location = 'examples_bilevel.html';">
        <a href="examples_bilevel.html">
            Bilevel Optimization
        </a>
            <div class="frame">
                <img src="bilevel.png"/>
            </div>
            Solve bilevel problems by KKT reformulations or with bilevel solvers like MibS.
    </div>
    <div class="card" onclick="window.location = 'examples_robust.html';">
        <a href="examples_robust.html">
            Robust Optimization
        </a>
        <div class="frame">
            <img src="robust.png" />
        </div>
        Handle uncertain problems using dualization or column-and-constraint generation algorithms.
    </div>
    <div class="card" onclick="window.location = 'examples_mixed_integer.html#examples_mixed_integer_branch_and_price';">
        <a href="examples_mixed_integer.html#examples_mixed_integer_branch_and_price">
            Branch-and-Price
        </a>
        <div class="frame">
            <img src="column-generation.png"/>
        </div>
        Solve large-scale problems efficiently with column generation and branch-and-price techniques.
    </div>
</div>

\section quick_start Quick Start

<div class="tabbed">
<ul>
  <li>
    <b class="tab-title">Linux</b>
```shell
echo "deb [arch=amd64 trusted=yes] https://henrilefebvre.com/apt stable main" | sudo tee /etc/apt/sources.list.d/idol.list
sudo apt-get update
sudo apt-get install idol
idol_cl --version
```
  </li>
  <li><b class="tab-title">Mac</b>
```shell
brew tap hlefebvr/idol
brew install idol
idol_cl --version
```
  </li>
  <li><b class="tab-title">From Source</b>
```shell
git clone https://github.com/hlefebvr/idol.git
mkdir -p idol/build && cd idol/build
cmake .. && cmake --build .
sudo cmake --install .
idol_cl --version
```
</li>
</ul>
</div>

\section robust_cli_example Robust optimization from the CLI

Keep the deterministic model, stage description, uncertainty parameterization and uncertainty set in separate files. Choose the algorithm and adversarial formulation at the command line:

```shell
idol_cl robust show model.mps --aux stages.aux --par params.par --unc uncertainty.mps

idol_cl robust solve model.mps --aux stages.aux --par params.par --unc uncertainty.mps \
    --algorithm SICG --separation D-KKT-SOS1 --complete-recourse --heuristic on

idol_cl robust solve model.mps --aux stages.aux --par params.par --unc uncertainty.mps \
    --algorithm CCG --separation ALD --verification deferred --inexact on
```

See \ref cli_reference for the available formulations and their assumptions.

\section highlights Highlights

<div id="feature-highlights">
<div class="feature"><b>Unified CLI</b><span class="feature-desc">Solve MILP, bilevel and robust problems in one interface, without writing a line of code.</span></div>
<div class="feature"><b>Composable C++ framework</b><span class="feature-desc">Build, combine and nest optimization algorithms — branch-and-bound, column generation, CCG and more.</span></div>
<div class="feature"><b>Solver interoperability</b><span class="feature-desc">Plug in Gurobi, CPLEX, HiGHS, GLPK and others; swap them out without rewriting your algorithm.</span></div>
<div class="feature"><b>Flexible modeling</b><span class="feature-desc">Express bilevel and robust structure via annotations; let idol wire up the decomposition automatically.</span></div>
</div>

\section independent_benchmarks Independent Benchmarks

An independently maintained benchmark campaign reports results of running
idol on the [Striplib](https://striplib.or.rwth-aachen.de/start/) collection
and other public instance libraries. The campaign is operated separately
from idol development; see
[henrilefebvre.com/idol-benchmark](https://henrilefebvre.com/idol-benchmark)
for the current reports, protocol, and raw per-instance data.

\section is_this_a_mip_solver Is this a MIP Solver?

`idol` and `idol_cl` are not a MIP solvers in themselves. In fact, they typically need to call external
solvers as a subroutines in more complex algorithms like, e.g., branch-and-cut-and-price algorithms, column-and-constraint generation or various reformulations.

The idea is to work hand in hand with existing and well-engineered optimization
software to enhance their possibilities. Not to replace them!

Another advantage of using idol is that you can easily switch between different solvers.
Write your model once and try different solvers.

The following MIP solvers are currently supported through `idol` and `idol_cl`:

* [Cplex](https://www.ibm.com/products/ilog-cplex-optimization-studio),
* [GLPK](https://www.gnu.org/software/glpk/),
* [Gurobi](https://www.gurobi.com/),
* [HiGHS](https://highs.dev/),
* [JuMP](https://jump.dev/) (Julia framework),
* [coin-or/Osi](https://github.com/coin-or/Osi) (gives you acccess to any Osi-compatible solver).
* [coin-or/MibS](https://github.com/coin-or/MibS) (the mixed-integer bilevel solver).

\section getting_started_with_idol The `idol` C++ Library

`idol` is the library underlying the command-line interface `idol_cl`.

It is a C++ framework for mathematical optimization designed to help you build new algorithms
for solving complex problems. The main philosophy behind idol is interoperability and ease of use.
Any algorithm can be seamlessly combined with any other algorithm to create a new one.

For instance, you can combine a branch-and-bound algorithm with a column-generation algorithm to create 
a branch-and-price algorithm. The following code is an actual compiling code using `idol`.

```cpp 
const auto branch_and_price = branch_and_bound + column_generation;
model.use(branch_and_price);
model.optimize();
```

Next is an example to show you how natural it is to use `idol`.

> Example
>
> Idol has a user-friendly interface which looks natural to people working in optimization. For instance,
> here is how you solve a knapsack problem instance with [Gurobi](https://www.gurobi.com/).
>
> ```cpp
> using namespace idol;
>
> const unsigned int n_items = 5;
> const std::vector<double> profit { 40., 50., 100., 95., 30., };
> const std::vector<double> weight { 2., 3.14, 1.98, 5., 3., };
> const double capacity = 10.;
>
> Env env;
>
> Model model(env);
> const auto x = model.add_vars(Dim<1>(n_items), 0., 1., Binary, 0., "x");
> model.add_ctr(idol_Sum(j, Range(n_items), weight[j] * x[j]) <= capacity);
> model.set_obj_expr(idol_Sum(j, Range(n_items), -profit[j] * x[j]));
>
> model.use(Gurobi());
> model.optimize();
>
> std::cout << "Status: " << model.get_status() << std::endl;
> std::cout << "Reason: " << model.get_reason() << std::endl;
> std::cout << "Time: " << model.optimizer().time().count() << std::endl;
> std::cout << "Objective value: " << model.get_best_obj() << std::endl;
> ```
