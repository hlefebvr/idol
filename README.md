# idol — A C++ Framework for Mathematical Optimization

![License](https://img.shields.io/github/license/hlefebvr/idol?color=blue)
![GitHub tag (latest by date)](https://img.shields.io/github/v/release/hlefebvr/idol?color=blue)
![GitHub Workflow Status (branch)](https://github.com/hlefebvr/idol/actions/workflows/tests.yml/badge.svg)
![GitHub issues](https://img.shields.io/github/issues-raw/hlefebvr/idol)
![Repo status](https://www.repostatus.org/badges/latest/active.svg)
[![codecov](https://codecov.io/github/hlefebvr/idol/branch/main/graph/badge.svg?token=BWMH5522QP)](https://app.codecov.io/gh/hlefebvr/idol)
[![GitHub sponsors](https://img.shields.io/github/sponsors/hlefebvr)](https://github.com/sponsors/hlefebvr)

**Documentation:** https://hlefebvr.github.io/idol/ &nbsp;|&nbsp;
**Contact:** henri.lefebvre@cnrs.fr

---

idol is a C++ framework for tackling complex mathematical optimization problems.
It is built around a single design principle: **algorithms should compose**.
Combine a branch-and-bound with a column generation, and you get a branch-and-price — in one line.

```cpp
const auto branch_and_price = branch_and_bound + column_generation;
model.use(branch_and_price);
model.optimize();
```

idol works with existing solvers (such as Gurobi, HiGHS, CPLEX, and SCIP) and
lets you build, combine, and experiment with algorithms on top of them.

The framework ships in two forms:

- **`idol` (C++ library)** — for building custom algorithms programmatically.
- **`idol_cl` (command-line interface)** — for solving MILP, bilevel, and robust problems directly from the terminal, without writing C++ code.

---

## Table of Contents

- [Installation](#installation)
- [idol\_cl — Command-Line Interface](#idol_cl--command-line-interface)
- [idol — C++ Library](#idol--c-library)
- [Supported Solvers](#supported-solvers)
- [Using idol for Research?](#using-idol-for-research)

---

## Installation

### Linux (amd64) — via apt

```shell
echo "deb [arch=amd64 trusted=yes] https://henrilefebvre.com/apt stable main" \
  | sudo tee /etc/apt/sources.list.d/idol.list
sudo apt-get update && sudo apt-get install idol
```

### macOS (arm64) — via Homebrew

```shell
brew tap hlefebvr/idol && brew update && brew install idol
```

Verify your installation with `idol_cl --version`.

### From Source — using the install script

The recommended source build. Automates fetching and building MibS (COIN-OR bilevel solver) alongside idol.

```shell
wget https://raw.githubusercontent.com/hlefebvr/idol/main/install_idol.sh
chmod +x install_idol.sh
./install_idol.sh
```

idol is installed in `./idol/dist` after completion.

### From Source — using CMake (expert users)

For full control over build options and install prefix:

```shell
git clone https://github.com/hlefebvr/idol.git
cd idol && mkdir build && cd build
cmake .. -DCMAKE_BUILD_TYPE=Release
make -j$(nproc) && sudo make install
```

See the documentation for more details.
To build the C++ library without `idol_cl` or its CLI11 dependency, configure
with `-DBUILD_CLI=OFF`.

---

## idol\_cl — Command-Line Interface

`idol_cl` solves MILP, bilevel, and robust optimization problems from the shell.
It reads `.lp` and `.mps` models. Bilevel problems use an `.aux` file; robust
problems use `.par` and uncertainty-set files, plus `.aux` for two-stage models.

```
idol_cl [global options] <problem> <subcommand> [file] [options]
```

**Problem types:** `milp` | `bilevel` | `robust`  
**Subcommands:** `solve` | `show`

Use `show` to inspect available methods and, with an instance, their requirements.

### Common Options

| Flag | Description |
|---|---|
| `--solver <name>` | General solver fallback |
| `--lp-solver <name>`, `--milp-solver <name>`, `--nlp-solver <name>` | Override `--solver` for generated LP, MILP/SOS, or nonlinear models |
| `--time-limit <s>` | Wall-clock time limit in seconds |
| `--thread-limit <n>` | Maximum number of threads |
| `--tol-feasibility`, `--tol-optimality`, `--tol-integrality` | Set model tolerances |
| `--tol-mip-relative-gap`, `--tol-mip-absolute-gap` | Set MIP gap tolerances |
| `--json-output FILE` | Write the result, configuration, named solutions, and available optimizer metrics as JSON |
| `--json-include solution-pool` | Also retain and report CCG/Benders/SICG master candidates, including their solve status |
| `--config, -c <file.ini>` | Load options from a configuration file |
| `--version, -v` | Print the version and detected third-party tools |

### Solving a MILP

```shell
idol_cl milp show
idol_cl milp solve problem.lp --solver HiGHS
idol_cl milp solve problem.mps --milp-solver Gurobi --time-limit 300 --thread-limit 4
```

Available solvers include `Gurobi`, `HiGHS`, `Cplex`, `GLPK`, `SCIP`, and `JuMP`, subject to their capabilities and availability.

### Solving a Bilevel Problem

Bilevel problems are described by a `.lp`/`.mps` file (high-point relaxation) and an `.aux` file annotating the lower-level variables and constraints.

```shell
idol_cl bilevel show problem.lp --aux problem.aux
idol_cl bilevel solve problem.lp --aux problem.aux --algorithm KKT-SOS1 --milp-solver SCIP
idol_cl bilevel solve problem.lp --aux problem.aux --algorithm MibS --milp-solver HiGHS --time-limit 600
idol_cl bilevel solve problem.lp --aux problem.aux --algorithm KKT-BigM \
    --bound-provider bounds.txt --milp-solver Gurobi
```

Available algorithms: `KKT-NLP`, `KKT-SOS1`, `KKT-BigM`, `SD-NLP`, `SD-MILP`, `BEERS`, `MibS`, and `PADM`.

`MibS` must be linked into the build; `BEERS` is loaded at run time. KKT and
strong-duality variants have different solver and bound requirements. See the
[CLI reference](https://hlefebvr.github.io/idol/cli_reference.html) for the
`.aux` format and method-specific options.

### Solving a Robust Problem

Robust problems use a deterministic `.lp`/`.mps` model, a `.par` file describing
uncertain coefficients, and an `.lp`/`.mps` model of the uncertainty set passed
with `--unc`. Two-stage problems also use an `.aux` file marking recourse.

```shell
idol_cl robust show problem.mps --aux stages.aux --par uncertainty.par \
    --unc uncertainty.mps
idol_cl robust solve problem.mps --aux stages.aux --par uncertainty.par \
    --unc uncertainty.mps --algorithm CCG --separation D-MILP \
    --separation-type unified --milp-solver Gurobi --time-limit 60
idol_cl robust solve problem.mps --aux stages.aux --par uncertainty.par \
    --unc uncertainty.mps --algorithm SICG --separation KKT-SOS1 \
    --milp-solver SCIP --thread-limit 4
```

The two solve commands assume a binary uncertainty set. Available robust
algorithms include `Benders`, `CCG`, `SICG`, `BBBB`, `CG-Indicator`, and
`Convexification`. For two-stage `CCG`, `Benders`, and `SICG`, `--separation`
selects the adversary formulation. `--separation-type` selects unified or
sequential feasibility and optimality separation. Formulations include KKT,
dualization, MibS, BEERS, and ALD variants. Their assumptions differ: direct ALD
variants such as `ALD/L-D` require continuous recourse and binary uncertainty.
When CMR is available, `idol_cl` can certify some zero-one uncertainty hulls;
`--zero-one-polytope` makes an explicit assertion when automatic detection is
unavailable or inconclusive. See the [robust CLI tutorial](https://hlefebvr.github.io/idol/cli_robust_basics.html)
for the input formats and method requirements.

---

## idol — C++ Library

The C++ library lets you build and compose optimization algorithms programmatically (C++20).
See the [online documentation](https://hlefebvr.github.io/idol/) for tutorials and a full API reference.

### Composable algorithms

The central idea is that algorithms are objects that combine naturally:

```cpp
const auto branch_and_bound = BranchAndBound()
        .with_branching_rule(MostInfeasible())
        .with_node_selection_rule(BestBound());
        
const auto column_generation = DantzigWolfeDecomposition(decomposition)
        .with_master_optimizer(Gurobi::ContinuousRelaxation())
        .with_default_sub_problem_spec(DantzigWolfe::SubProblem().add_optimizer(Gurobi()));

const auto branch_and_price =  branch_and_bound + column_generation;

model.use(branch_and_price);
model.optimize();
```

The same pattern applies to bilevel and robust algorithms:

```cpp
// Bilevel: KKT single-level reformulation solved by Gurobi

model.use(Bilevel::KKT() + Gurobi());

// Robust: column-and-constraint generation with a Gurobi adversary

auto ccg = idol::Robust::ColumnAndConstraintGeneration(robust_description, bilevel_description);
ccg.with_initial_scenario_by_maximization(GLPK());
ccg.with_master_optimizer(HiGHS());

auto kkt = idol::Bilevel::KKT() + Gurobi();
kkt.with_sos1_constraints(true);

auto optimality_separation = idol::Robust::CCG::OptimalitySeparation();
optimality_separation.with_bilevel_optimizer(kkt);

ccg.add_separation(optimality_separation);

model.use(ccg);
model.optimize();
```

### Interfacing with solvers

Switch the underlying solver without rewriting your model:

```cpp
model.use(Gurobi());   // or HiGHS(), GLPK(), JuMP(), and others!
model.optimize();
```

---

## Supported Solvers

| Solver | License | Notes                                                    |
|---|---|----------------------------------------------------------|
| [Gurobi](https://www.gurobi.com/) | Commercial | Free academic license available                          |
| [CPLEX](https://www.ibm.com/products/ilog-cplex-optimization-studio) | Commercial | Free academic license available                          |
| [HiGHS](https://github.com/ERGO-Code/HiGHS) | Open source | Free for all                                             |
| [GLPK](https://www.gnu.org/software/glpk/) | Open source | Free for all                                             |
| [SCIP](https://www.scipopt.org/) | Open source | Loaded at run time (SCIP 10 or later) |
| [COIN-OR Osi](https://github.com/coin-or/Osi) | Open source | Interface to supported COIN-OR solver backends |
| [JuMP](https://github.com/jump-dev/JuMP.jl) (Julia) | Open source | Via embedded Julia bridge (can use any solver from JuMP) |
| [coin-or/MibS](https://github.com/coin-or/MibS) | Open source | Bilevel solver linked at build time |
| [BEERS](https://beers-solver.com/) | Open source | Bilevel solver loaded at run time |

Run `idol_cl --version` to see detected third-party tools, and use
`idol_cl milp show`, `idol_cl bilevel show`, or `idol_cl robust show` to inspect
the requirements for a particular model and method.

---

## Using idol for Research?

If you use idol in a research project or publication, feel free to reach out:
**henri.lefebvre@cnrs.fr**
