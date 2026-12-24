add_subdirectory(wrappers)

idol_add_catch_executable(test_padm padm.test.cpp)
idol_register_catch_test(padm.formulation test_padm "[padm-formulation]" "padm;modeling;GLPK;free-solver")
idol_register_catch_test(padm.styles test_padm "[padm-styles]" "padm;GLPK;free-solver")
idol_register_catch_test(padm.single_block test_padm "[padm-single-block]" "padm;GLPK;free-solver")
idol_register_catch_test(padm.shared_variable test_padm "[padm-shared]" "padm;GLPK;free-solver")
idol_register_catch_test(padm.validation test_padm "[padm-validation]" "padm;modeling;free-solver")
idol_register_catch_test(padm.bilevel.strong_duality test_padm "[padm-strong-duality]" "padm;bilevel;Gurobi;commercial-solver")
idol_register_catch_test(padm.bilevel.direct test_padm "[padm-bilevel]" "padm;bilevel;Gurobi;commercial-solver")
idol_register_catch_test(padm.bilevel.edits test_padm "[padm-bilevel-edits]" "padm;bilevel;Gurobi;commercial-solver")

idol_add_catch_executable(test_strong_duality strong-duality.test.cpp)
idol_register_catch_test(strong_duality.multi_follower test_strong_duality "[strong-duality-multi-follower]" "bilevel;modeling;GLPK;free-solver")
idol_register_catch_test(strong_duality.rejects_dependent_followers test_strong_duality "[strong-duality-dependent-followers]" "bilevel;modeling;free-solver")

idol_add_catch_executable(test_bilevel_augmented_lagrangian augmented-lagrangian.test.cpp)
idol_register_catch_test(bilevel.augmented_lagrangian test_bilevel_augmented_lagrangian "[augmented-lagrangian]" "bilevel;GLPK;free-solver")
idol_register_catch_test(bilevel.augmented_lagrangian.Gurobi test_bilevel_augmented_lagrangian "[augmented-lagrangian-solver]" "bilevel;Gurobi;commercial-solver")

idol_add_catch_executable(test_kkt_scip kkt-scip.test.cpp)
idol_register_catch_test(kkt.SCIP test_kkt_scip "[kkt-scip]" "bilevel;KKT;SCIP;free-solver")

# The KKT reformulation with big-M complementarity (MILP) and with complementarity products (NLP), against SOS1; SCIP.
idol_add_catch_executable(test_kkt_variants kkt-variants.test.cpp)
idol_register_catch_test(kkt.big_M test_kkt_variants "[kkt-big-m]" "bilevel;KKT;SCIP;free-solver")
idol_register_catch_test(kkt.NLP test_kkt_variants "[kkt-nlp]" "bilevel;KKT;SCIP;free-solver")

# Zero-sum LP games, dualized: as an NLP (SCIP) and, with bounds on the duals, as a linearized MILP (GLPK).
idol_add_catch_executable(test_bilevel_minmax_dualize minmax-dualize.test.cpp)
idol_register_catch_test(bilevel.minmax_dualize test_bilevel_minmax_dualize "[minmax-dualize]"
        "bilevel;GLPK;SCIP;free-solver")

if(BUILD_CLI)
add_test(NAME bilevel.cli.configured-algorithms
        COMMAND ${CMAKE_COMMAND} -DCLI=$<TARGET_FILE:idol_cl>
                -DDATA=${CMAKE_SOURCE_DIR}/tests/data/bilevel/cli
                -DHAS_MIBS=${USE_MIBS}
                -P ${CMAKE_CURRENT_SOURCE_DIR}/configured-cli.cmake)
set_tests_properties(bilevel.cli.configured-algorithms PROPERTIES
        LABELS "bilevel;CLI;GLPK;SCIP;free-solver" TIMEOUT 30)
endif()

# Pessimistic bilevel problems through their optimistic reformulation (KKT with SOS1, SCIP).
idol_add_catch_executable(test_bilevel_pessimistic pessimistic.test.cpp)
idol_register_catch_test(bilevel.pessimistic test_bilevel_pessimistic "[pessimistic]" "bilevel;KKT;SCIP;free-solver")

# Beers is loaded at run time (IDOL_BEERS_PATH); the reference values come from the KKT reformulation, solved by SCIP.
idol_add_catch_executable(test_bilevel_beers beers.test.cpp)
idol_register_catch_test(bilevel.Beers test_bilevel_beers "[beers]" "bilevel;Beers;SCIP;free-solver")

# The tests above that need a quadratic or MILP solver use Gurobi; the solver is chosen at run time (test-solver.h), and
# the same tests also run with SCIP.
idol_register_catch_test(padm.bilevel.strong_duality.SCIP test_padm "[padm-strong-duality]" "padm;bilevel;SCIP;free-solver")
idol_register_catch_test(padm.bilevel.direct.SCIP test_padm "[padm-bilevel]" "padm;bilevel;SCIP;free-solver")
idol_register_catch_test(padm.bilevel.edits.SCIP test_padm "[padm-bilevel-edits]" "padm;bilevel;SCIP;free-solver")
idol_register_catch_test(bilevel.augmented_lagrangian.SCIP test_bilevel_augmented_lagrangian
        "[augmented-lagrangian-solver],[augmented-lagrangian-scip]" "bilevel;SCIP;free-solver")
set_tests_properties(padm.bilevel.strong_duality.SCIP padm.bilevel.direct.SCIP padm.bilevel.edits.SCIP
        bilevel.augmented_lagrangian.SCIP PROPERTIES ENVIRONMENT "IDOL_TEST_SOLVER=SCIP")

idol_add_catch_executable(test_kkt kkt.test.cpp)
idol_register_catch_test(kkt.edits test_kkt "[kkt-edits]" "bilevel;KKT;Gurobi;commercial-solver")
