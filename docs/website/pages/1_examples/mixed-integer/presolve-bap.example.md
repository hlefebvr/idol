\page example_mixed_integer_presolve_bap presolve-bap
\brief Uses branch-and-bound presolve metadata in a custom Dantzig--Wolfe pricing optimizer.

This example applies continuous-column scaling before a Dantzig--Wolfe node optimizer. It compares a generic GLPK
pricing optimizer with a `LambdaOptimizer` that reconstructs original units from
`Presolvers::StandardScaling::Info`, uses the current pricing cost, and converts its result back to pricing-model
coordinates. A third solve protects the domain-specific variable from scaling.

See \ref lib_milp_bnb_presolve_custom_pricing for the coordinate convention and interoperability contract.

\include ../examples/mixed-integer/presolve-bap.example.cpp
