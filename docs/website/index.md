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
            <a class="solver-badge" href="https://www.gurobi.com/">Gurobi</a>
            <a class="solver-badge" href="https://www.ibm.com/products/ilog-cplex-optimization-studio">CPLEX</a>
            <a class="solver-badge" href="https://highs.dev/">HiGHS</a>
            <a class="solver-badge" href="https://www.gnu.org/software/glpk/glpk.html">GLPK</a>
            <a class="solver-badge" href="https://github.com/coin-or/Cbc">CBC</a>
            <a class="solver-badge" href="https://www.scipopt.org/">SCIP</a>
            <a class="solver-badge" href="https://github.com/coin-or/MibS">MibS</a>
            <a class="solver-badge" href="https://beers-solver.com/">BEERS</a>
            <a class="solver-badge" href="https://jump.dev/">JuMP</a>
        </span>
    </span>
    <div class="hero-terminal">
        <div id="cli" aria-label="Command-line examples" aria-live="off">
            <div class="terminal-title"><span class="terminal-dot"></span>idol_cl</div>
<pre class="terminal-code"><span class="term-prompt">$</span> <span class="term-command">idol_cl</span> milp solve model.mps \
  <span class="term-option">--milp-solver</span> <span class="term-value">HiGHS</span> \
  <span class="term-option">--time-limit</span> <span class="term-value">60</span> \
  <span class="term-option">--thread-limit</span> <span class="term-value">4</span></pre>
        </div>
    </div>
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

\htmlonly
<div class="home-section-heading" id="quick_start"><span class="home-eyebrow">01 / Start here</span><h2>Install idol</h2><p>Choose your platform and get the CLI and C++ library together.</p></div>

<div class="home-install-grid">
  <div class="home-install-card"><span class="home-install-platform">Linux <span>APT</span></span><pre><code>echo "deb [arch=amd64 trusted=yes] https://henrilefebvre.com/apt stable main" | sudo tee /etc/apt/sources.list.d/idol.list
sudo apt-get update
sudo apt-get install idol</code></pre></div>
  <div class="home-install-card"><span class="home-install-platform">macOS <span>Homebrew</span></span><pre><code>brew tap hlefebvr/idol
brew install idol
idol_cl --version</code></pre></div>
  <div class="home-install-card"><span class="home-install-platform">Any platform <span>Source</span></span><pre><code>git clone https://github.com/hlefebvr/idol.git
cmake -S idol -B idol/build
cmake --build idol/build</code></pre></div>
</div>
<div class="home-section-heading" id="highlights"><span class="home-eyebrow">02 / What you can build</span><h2>One toolkit, many methods</h2><p>Use a ready-made algorithm or compose the pieces you need.</p></div>

<div id="feature-highlights">
<div class="feature"><b>Unified CLI</b><span class="feature-desc">Solve MILP, bilevel and robust problems in one interface, without writing a line of code.</span></div>
<div class="feature"><b>Composable C++ framework</b><span class="feature-desc">Build, combine and nest optimization algorithms — branch-and-bound, column generation, CCG and more.</span></div>
<div class="feature"><b>Solver interoperability</b><span class="feature-desc">Plug in Gurobi, CPLEX, HiGHS, GLPK and others; swap them out without rewriting your algorithm.</span></div>
<div class="feature"><b>Flexible modeling</b><span class="feature-desc">Express bilevel and robust structure via annotations; let idol wire up the decomposition automatically.</span></div>
</div>
<div class="home-more-grid">
  <div class="home-more-card home-code-card" id="getting_started_with_idol"><span class="home-eyebrow">The C++ library</span><h2>Compose an algorithm.</h2><p>Combine optimizers through the same model interface, then solve.</p><pre><code><span>const auto</span> branch_and_price =
    branch_and_bound + column_generation;
model.use(branch_and_price);
model.optimize();</code></pre><a href="lib_tutorials.html">Explore C++ tutorials <span aria-hidden="true">↗</span></a></div>
  <div class="home-more-card home-research-card" id="independent_benchmarks"><span class="home-eyebrow">Benchmarks</span><h2>See how it performs.</h2><p>Browse reports, protocols and per-instance data from an independently maintained campaign on Striplib and other public instance libraries.</p><a href="https://henrilefebvre.com/idol-benchmark">Explore benchmark results <span aria-hidden="true">↗</span></a><div class="home-research-art" aria-hidden="true"><i></i><i></i><i></i><i></i><i></i><i></i><i></i></div></div>
</div>
\endhtmlonly
