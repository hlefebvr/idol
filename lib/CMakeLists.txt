add_library(idol STATIC
        include/idol/general/numericals.h
        include/idol/general/utils/Optional.h
        include/idol/general/utils/Map.h
        include/idol/modeling.h
        include/idol/mixed-integer/modeling/parameters/Param.h
        include/idol/mixed-integer/modeling/Types.h
        include/idol/mixed-integer/modeling/constraints/TempCtr.h
        src/mixed-integer/modeling/constraints/TempCtr.cpp
        include/idol/general/utils/IteratorForward.h
        include/idol/mixed-integer/modeling/variables/TempVar.h
        include/idol/general/utils/Set.h
        include/idol/general/utils/exceptions/NotImplemented.h
        include/idol/mixed-integer/modeling/expressions/LinExpr.h
        src/mixed-integer/problems/generalized-assignment-problem/GAP_Instance.cpp
        include/idol/mixed-integer/problems/knapsack-problem/KP_Instance.h
        src/mixed-integer/problems/knapsack-problem/KP_Instance.cpp
        include/idol/mixed-integer/problems/multiple-knapsack-problem/MKP_Instance.h
        src/mixed-integer/problems/multiple-knapsack-problem/MKP_Instance.cpp
        include/idol/mixed-integer/modeling/expressions/AffExpr.h
        include/idol/mixed-integer/modeling/expressions/operations/operators.h
        src/mixed-integer/problems/facility-location-problem/FLP_Instance.cpp
        include/idol/mixed-integer/problems/facility-location-problem/FLP_Instance.h
        include/idol/mixed-integer/problems/helpers/distances.h
        include/idol/mixed-integer/problems/helpers/parse_delimited.h
        include/idol/mixed-integer/modeling/expressions/operations/operators_utils.h
        include/idol/mixed-integer/modeling/models/Model.h
        include/idol/mixed-integer/modeling/models/IIS.h
        include/idol/mixed-integer/modeling/objects/Env.h
        include/idol/mixed-integer/modeling/variables/Var.h
        src/mixed-integer/modeling/objects/Env.cpp
        include/idol/mixed-integer/modeling/variables/VarVersion.h
        include/idol/mixed-integer/modeling/objects/Versions.h
        include/idol/mixed-integer/modeling/objects/Object.h
        include/idol/mixed-integer/modeling/objects/ObjectId.h
        src/mixed-integer/modeling/models/Model.cpp
        include/idol/mixed-integer/modeling/read_from_striplib.h
        src/mixed-integer/modeling/read_from_striplib.cpp
        include/idol/mixed-integer/modeling/write_to_striplib.h
        src/mixed-integer/modeling/write_to_striplib.cpp
        include/idol/mixed-integer/modeling/constraints/Ctr.h
        include/idol/mixed-integer/modeling/constraints/CtrVersion.h
        include/idol/mixed-integer/modeling/objects/Version.h
        src/mixed-integer/modeling/variables/Var.cpp
        src/mixed-integer/modeling/constraints/Ctr.cpp
        include/idol/general/optimizers/Optimizer.h
        include/idol/mixed-integer/optimizers/wrappers/Gurobi/Optimizers_Gurobi.h
        include/idol/general/optimizers/OptimizerWithLazyUpdates.h
        src/mixed-integer/optimizers/wrappers/Gurobi/Optimizers_Gurobi.cpp
        src/general/optimizers/Optimizer.cpp
        include/idol/general/optimizers/Algorithm.h
        src/general/optimizers/Algorithm.cpp
        src/general/optimizers/Timer.cpp
        include/idol/mixed-integer/modeling/annotations/Annotation.h
        src/mixed-integer/modeling/annotations/impl_Annotation.cpp
        include/idol/mixed-integer/modeling/annotations/impl_Annotation.h
        include/idol/mixed-integer/modeling/models/Model.h
        include/idol/general/utils/GeneratorPool.h
        include/idol/general/utils/types.h
        include/idol/mixed-integer/optimizers/wrappers/GLPK/Optimizers_GLPK.h
        include/idol/solvers.h
        src/mixed-integer/optimizers/wrappers/GLPK/Optimizers_GLPK.cpp
        include/idol/mixed-integer/optimizers/branch-and-bound/Optimizers_BranchAndBound.h
        include/idol/general/optimizers/OptimizerFactory.h
        include/idol/general/optimizers/OptimizerFactoryWithUniversalCallbacks.h
        include/idol/mixed-integer/optimizers/branch-and-bound/BranchAndBound.h
        include/idol/mixed-integer/optimizers/branch-and-bound/branching-rules/factories/BranchingRuleFactory.h
        include/idol/mixed-integer/optimizers/branch-and-bound/node-selection-rules/factories/NodeSelectionRuleFactory.h
        include/idol/mixed-integer/optimizers/branch-and-bound/node-selection-rules/factories/DepthFirst.h
        include/idol/mixed-integer/optimizers/branch-and-bound/branching-rules/impls/BranchingRule.h
        include/idol/mixed-integer/optimizers/branch-and-bound/node-selection-rules/impls/NodeSelectionRule.h
        include/idol/mixed-integer/optimizers/branch-and-bound/nodes/Node.h
        include/idol/mixed-integer/optimizers/branch-and-bound/nodes/NodeUpdator.h
        include/idol/mixed-integer/optimizers/branch-and-bound/node-selection-rules/impls/DepthFirst.h
        include/idol/mixed-integer/optimizers/branch-and-bound/node-selection-rules/factories/BreadthFirst.h
        include/idol/mixed-integer/optimizers/branch-and-bound/node-selection-rules/factories/WorstBound.h
        include/idol/mixed-integer/optimizers/branch-and-bound/node-selection-rules/factories/BestBound.h
        include/idol/mixed-integer/optimizers/branch-and-bound/node-selection-rules/impls/WorstBound.h
        include/idol/mixed-integer/optimizers/branch-and-bound/node-selection-rules/impls/BestBound.h
        include/idol/mixed-integer/optimizers/branch-and-bound/node-selection-rules/impls/BreadthFirst.h
        include/idol/mixed-integer/optimizers/wrappers/Gurobi/Gurobi.h
        include/idol/mixed-integer/optimizers/wrappers/GLPK/GLPK.h
        src/mixed-integer/optimizers/wrappers/Gurobi/Gurobi.cpp
        src/mixed-integer/optimizers/wrappers/GLPK/GLPK.cpp
        include/idol/mixed-integer/optimizers/branch-and-bound/callbacks/BranchAndBoundCallbackFactory.h
        include/idol/mixed-integer/optimizers/callbacks/heuristics/IntegerMaster.h
        src/mixed-integer/optimizers/wrappers/Gurobi/GurobiCallbackI.cpp
        include/idol/mixed-integer/optimizers/callbacks/Callback.h
        src/mixed-integer/optimizers/callbacks/Callback.cpp
        include/idol/mixed-integer/optimizers/callbacks/cutting-planes/CutSeparation.h
        src/mixed-integer/optimizers/callbacks/CutSeparation.cpp
        include/idol/mixed-integer/optimizers/callbacks/cutting-planes/LazyCutCallback.h
        include/idol/mixed-integer/optimizers/callbacks/cutting-planes/UserCutCallback.h
        include/idol/mixed-integer/optimizers/callbacks/CallbackFactory.h
        include/idol/mixed-integer/optimizers/branch-and-bound/callbacks/BranchAndBoundCallback.h
        include/idol/mixed-integer/optimizers/branch-and-bound/callbacks/AbstractBranchAndBoundCallbackI.h
        include/idol/mixed-integer/optimizers/branch-and-bound/callbacks/CallbackAsBranchAndBoundCallback.h
        include/idol/mixed-integer/problems/staff-rostering-problem/SRP_Instance.h
        src/mixed-integer/problems/staff-rostering-problem/SRP_Instance.cpp
        include/idol/mixed-integer/optimizers/callbacks/heuristics/SimpleRounding.h
        src/mixed-integer/optimizers/callbacks/heuristics/SimpleRounding.cpp
        include/idol/mixed-integer/optimizers/callbacks/heuristics/RENS.h
        src/mixed-integer/optimizers/callbacks/heuristics/RENS.cpp
        include/idol/mixed-integer/optimizers/callbacks/heuristics/LocalBranching.h
        src/mixed-integer/optimizers/callbacks/heuristics/LocalBranching.cpp
        include/idol/mixed-integer/optimizers/branch-and-bound/branching-rules/impls/VariableBranching.h
        include/idol/mixed-integer/optimizers/branch-and-bound/branching-rules/factories/VariableBranching.h
        include/idol/mixed-integer/optimizers/branch-and-bound/branching-rules/factories/MostInfeasible.h
        include/idol/mixed-integer/optimizers/branch-and-bound/branching-rules/impls/MostInfeasible.h
        include/idol/mixed-integer/optimizers/branch-and-bound/branching-rules/factories/LeastInfeasible.h
        include/idol/mixed-integer/optimizers/branch-and-bound/branching-rules/impls/LeastInfeasible.h
        include/idol/mixed-integer/optimizers/branch-and-bound/branching-rules/factories/UniformlyRandom.h
        include/idol/mixed-integer/optimizers/branch-and-bound/branching-rules/impls/UniformlyRandom.h
        include/idol/mixed-integer/optimizers/branch-and-bound/branching-rules/factories/FirstInfeasibleFound.h
        include/idol/mixed-integer/optimizers/branch-and-bound/branching-rules/impls/FirstInfeasibleFound.h
        include/idol/mixed-integer/optimizers/branch-and-bound/branching-rules/factories/StrongBranching.h
        include/idol/mixed-integer/optimizers/branch-and-bound/branching-rules/impls/StrongBranching.h
        include/idol/mixed-integer/optimizers/branch-and-bound/branching-rules/impls/NodeScoreFunction.h
        src/mixed-integer/optimizers/branch-and-bound/branching-rules/factories/StrongBranching.cpp
        include/idol/mixed-integer/optimizers/branch-and-bound/branching-rules/impls/strong-branching/StrongBranchingPhase.h
        src/mixed-integer/optimizers/branch-and-bound/branching-rules/factories/StrongBranchingPhase.cpp
        include/idol/mixed-integer/optimizers/branch-and-bound/branching-rules/factories/PseudoCost.h
        include/idol/mixed-integer/optimizers/branch-and-bound/branching-rules/impls/PseudoCost.h
        include/idol/mixed-integer/optimizers/branch-and-bound/nodes/DefaultNodeInfo.h
        include/idol/mixed-integer/optimizers/branch-and-bound/nodes/DefaultNodeUpdator.h
        src/mixed-integer/optimizers/branch-and-bound/nodes/DefaultNodeInfo.cpp
        include/idol/mixed-integer/optimizers/wrappers/HiGHS/HiGHS.h
        src/mixed-integer/optimizers/wrappers/HiGHS/HiGHS.cpp
        src/mixed-integer/optimizers/wrappers/HiGHS/Optimizers_HiGHS.cpp
        include/idol/mixed-integer/optimizers/wrappers/SCIP/SCIP.h
        src/mixed-integer/optimizers/wrappers/SCIP/SCIP.cpp
        include/idol/mixed-integer/optimizers/wrappers/SCIP/Optimizers_SCIP.h
        src/mixed-integer/optimizers/wrappers/SCIP/Optimizers_SCIP.cpp
        include/idol/mixed-integer/optimizers/wrappers/SCIP/SCIPCallbackI.h
        src/mixed-integer/optimizers/wrappers/SCIP/SCIPCallbackI.cpp
        include/idol/mixed-integer/optimizers/wrappers/SCIP/headers/header_scip.h
        include/idol/mixed-integer/optimizers/branch-and-bound/node-selection-rules/factories/BestEstimate.h
        include/idol/mixed-integer/optimizers/branch-and-bound/node-selection-rules/impls/BestEstimate.h
        include/idol/mixed-integer/optimizers/branch-and-bound/branching-rules/impls/Diver.h
        include/idol/mixed-integer/optimizers/branch-and-bound/branching-rules/factories/Diver.h
        include/idol/mixed-integer/optimizers/callbacks/watchers/ExportBranchAndBoundTreeToCSV.h
        include/idol/mixed-integer/optimizers/dantzig-wolfe/DantzigWolfeDecomposition.h
        src/mixed-integer/optimizers/dantzig-wolfe/DantzigWolfeDecomposition.cpp
        include/idol/mixed-integer/optimizers/dantzig-wolfe/SubProblem.h
        src/mixed-integer/optimizers/dantzig-wolfe/SubProblem.cpp
        include/idol/mixed-integer/optimizers/dantzig-wolfe/Formulation.h
        src/mixed-integer/optimizers/dantzig-wolfe/Formulation.cpp
        include/idol/mixed-integer/optimizers/dantzig-wolfe/Optimizers_DantzigWolfeDecomposition.h
        src/mixed-integer/optimizers/dantzig-wolfe/Optimizers_DantzigWolfeDecomposition.cpp
        include/idol/mixed-integer/optimizers/dantzig-wolfe/infeasibility-strategies/DantzigWolfeInfeasibilityStrategy.h
        include/idol/mixed-integer/optimizers/dantzig-wolfe/ColumnGeneration.h
        src/mixed-integer/optimizers/dantzig-wolfe/ColumnGeneration.cpp
        include/idol/mixed-integer/optimizers/dantzig-wolfe/infeasibility-strategies/FarkasPricing.h
        src/mixed-integer/optimizers/dantzig-wolfe/infeasibility-strategies/FarkasPricing.cpp
        src/mixed-integer/optimizers/dantzig-wolfe/infeasibility-strategies/DantzigWolfeInfeasibilityStrategy.cpp
        include/idol/mixed-integer/optimizers/dantzig-wolfe/stabilization/DualPriceSmoothingStabilization.h
        include/idol/mixed-integer/optimizers/dantzig-wolfe/stabilization/Neame.h
        include/idol/mixed-integer/optimizers/dantzig-wolfe/stabilization/Wentges.h
        include/idol/mixed-integer/optimizers/presets/BranchAndPrice.h
        include/idol/mixed-integer/optimizers/dantzig-wolfe/stabilization/NoStabilization.h
        include/idol/mixed-integer/optimizers/dantzig-wolfe/infeasibility-strategies/ArtificialCosts.h
        src/mixed-integer/optimizers/dantzig-wolfe/infeasibility-strategies/ArtificialCosts.cpp
        include/idol/mixed-integer/optimizers/dantzig-wolfe/logs/Factory.h
        include/idol/mixed-integer/optimizers/dantzig-wolfe/logs/Info.h
        src/mixed-integer/optimizers/dantzig-wolfe/logs/Info.cpp
        include/idol/general/optimizers/logs.h
        include/idol/mixed-integer/optimizers/branch-and-bound/branching-rules/factories/BranchingWithPriority.h
        src/general/optimizers/logs.cpp
        include/idol/mixed-integer/optimizers/branch-and-bound/branching-rules/impls/BranchingWithPriority.h
        include/idol/mixed-integer/optimizers/branch-and-bound/nodes/BranchingDecision.h
        include/idol/general/utils/Pair.h
        include/idol/mixed-integer/optimizers/callbacks/cutting-planes/KnapsackCover.h
        include/idol/mixed-integer/optimizers/branch-and-bound/logs/Factory.h
        include/idol/mixed-integer/optimizers/branch-and-bound/logs/Info.h
        include/idol/general/utils/Finally.h
        src/bilevel/optimizers/wrappers/Beers/Beers.cpp
        include/idol/bilevel/optimizers/wrappers/Beers/Beers.h
        src/bilevel/optimizers/wrappers/Beers/Optimizers_Beers.cpp
        include/idol/bilevel/optimizers/wrappers/Beers/Optimizers_Beers.h
        src/bilevel/optimizers/wrappers/MibS/MibS.cpp
        include/idol/bilevel/optimizers/wrappers/MibS/MibS.h
        src/bilevel/optimizers/wrappers/MibS/Optimizers_MibS.cpp
        include/idol/bilevel/optimizers/wrappers/MibS/Optimizers_MibS.h
        src/bilevel/optimizers/wrappers/MibS/impl_MibSFromAPI.cpp
        include/idol/bilevel/optimizers/wrappers/MibS/impl_MibSFromAPI.h
        src/mixed-integer/optimizers/wrappers/Osi/OsiIdolSolverInterface.cpp
        include/idol/mixed-integer/optimizers/wrappers/Osi/OsiIdolSolverInterface.h
        src/mixed-integer/optimizers/wrappers/Osi/Osi.cpp
        include/idol/mixed-integer/optimizers/wrappers/Osi/Osi.h
        src/mixed-integer/optimizers/wrappers/Osi/Optimizers_Osi.cpp
        include/idol/mixed-integer/optimizers/wrappers/Osi/Optimizers_Osi.h
        include/idol/bilevel/modeling/read_from_file.h
        src/bilevel/modeling/read_from_file.cpp
        include/idol/bilevel/modeling/Description.h
        include/idol/bilevel/modeling/write_to_file.h
        src/bilevel/modeling/write_to_file.cpp
        include/idol/general/utils/LimitedWidthStream.h
        include/idol/bilevel/optimizers/wrappers/MibS/impl_MibSFromFile.h
        src/bilevel/optimizers/wrappers/MibS/impl_MibSFromFile.cpp
        include/idol/general/utils/SilentMode.h
        src/mixed-integer/optimizers/padm/PADM.cpp
        include/idol/mixed-integer/optimizers/padm/PADM.h
        src/mixed-integer/optimizers/padm/Optimizers_PADM.cpp
        include/idol/mixed-integer/optimizers/padm/Optimizers_PADM.h
        src/mixed-integer/optimizers/padm/Formulation.cpp
        include/idol/mixed-integer/optimizers/padm/Formulation.h
        src/mixed-integer/optimizers/padm/SubProblem.cpp
        include/idol/mixed-integer/optimizers/padm/SubProblem.h
        src/mixed-integer/optimizers/padm/PenaltyUpdates.cpp
        include/idol/mixed-integer/optimizers/padm/PenaltyUpdates.h
        src/mixed-integer/optimizers/padm/PenaltyMethod.cpp
        include/idol/mixed-integer/optimizers/padm/PenaltyMethod.h
        include/idol/bilevel/optimizers/wrappers/MibS/impl_MibS.h
        include/idol/general/utils/uuid.h
        src/general/utils/uuid.cpp
        include/idol/mixed-integer/optimizers/callbacks/watchers/PlotManager.h
        src/mixed-integer/optimizers/callbacks/watchers/PlotManager.cpp
        include/idol/mixed-integer/optimizers/callbacks/watchers/Plots_OptimalityGap.h
        src/mixed-integer/optimizers/callbacks/watchers/Plots_OptimalityGap.cpp
        include/idol/general/utils/SparseVector.h
        include/idol/general/utils/sort.h
        include/idol/general/utils/Point.h
        src/mixed-integer/modeling/variables/VarVersion.cpp
        src/mixed-integer/modeling/constraints/CtrVersion.cpp
        include/idol/mixed-integer/modeling/expressions/QuadExpr.h
        include/idol/mixed-integer/modeling/constraints/QCtr.h
        include/idol/mixed-integer/modeling/constraints/QCtrVersion.h
        include/idol/mixed-integer/modeling/constraints/TempQCtr.h
        src/mixed-integer/modeling/constraints/QCtrVersion.cpp
        src/mixed-integer/modeling/constraints/QCtr.cpp
        include/idol/general/utils/GenerationPattern.h
        include/idol/mixed-integer/modeling/models/KKT.h
        src/mixed-integer/modeling/models/KKT.cpp
        include/idol/mixed-integer/optimizers/callbacks/ReducedCostFixing.h
        include/idol/robust/modeling/Description.h
        src/robust/modeling/Description.cpp
        include/idol/bilevel/optimizers/KKT/KKT.h
        include/idol/bilevel/optimizers/KKT/Optimizers_KKT.h
        src/bilevel/optimizers/KKT/KKT.cpp
        src/bilevel/optimizers/StrongDuality/StrongDuality.cpp
        src/bilevel/optimizers/KKT/Optimizers_KKT.cpp
        src/bilevel/optimizers/StrongDuality/Optimizers_StrongDuality.cpp
        include/idol/robust/optimizers/column-and-constraint-generation/ColumnAndConstraintGeneration.h
        src/robust/optimizers/column-and-constraint-generation/ColumnAndConstraintGeneration.cpp
        include/idol/robust/optimizers/column-and-constraint-generation/Optimizers_ColumnAndConstraintGeneration.h
        src/robust/optimizers/column-and-constraint-generation/Optimizers_ColumnAndConstraintGeneration.cpp
        include/idol/robust/optimizers/column-and-constraint-generation/Formulation.h
        src/robust/optimizers/column-and-constraint-generation/Formulation.cpp
        include/idol/bilevel/optimizers/PessimisticAsOptimistic/PessimisticAsOptimistic.h
        src/bilevel/optimizers/PessimisticAsOptimistic/PessimisticAsOptimistic.cpp
        include/idol/bilevel/optimizers/BilevelOptimizerInterface.h
        include/idol/bilevel/optimizers/DeferredCertification.h
        src/bilevel/optimizers/PessimisticAsOptimistic/Optimizers_PessimisticAsOptimistic.cpp
        include/idol/bilevel/optimizers/PessimisticAsOptimistic/Optimizers_PessimisticAsOptimistic.h
        include/idol/mixed-integer/optimizers/wrappers/Cplex/Cplex.h
        src/mixed-integer/optimizers/wrappers/Cplex/Cplex.cpp
        include/idol/mixed-integer/optimizers/wrappers/Cplex/Optimizers_Cplex.h
        src/mixed-integer/optimizers/wrappers/Cplex/Optimizers_Cplex.cpp
        include/idol/mixed-integer/optimizers/wrappers/Cplex/CplexCallbackI.h
        src/mixed-integer/optimizers/wrappers/Cplex/CplexCallbackI.cpp
        include/idol/mixed-integer/modeling/constraints/SOSCtr.h
        include/idol/mixed-integer/modeling/constraints/SOSCtrVersion.h
        src/mixed-integer/modeling/constraints/SOSCtr.cpp
        include/idol/bilevel/optimizers/MinMaxDualize/MinMax_Dualize.h
        include/idol/bilevel/optimizers/MinMaxDualize/Optimizers_MinMax_Dualize.h
        src/bilevel/optimizers/MinMaxDualize/MinMax_Dualize.cpp
        src/bilevel/optimizers/MinMaxDualize/Optimizers_MinMax_Dualize.cpp
        include/idol/bilevel/optimizers/MinMaxAugmentedLagrangian/MinMax_AugmentedLagrangian.h
        include/idol/bilevel/optimizers/MinMaxAugmentedLagrangian/Optimizers_MinMax_AugmentedLagrangian.h
        src/bilevel/optimizers/MinMaxAugmentedLagrangian/MinMax_AugmentedLagrangian.cpp
        src/bilevel/optimizers/MinMaxAugmentedLagrangian/Problem.h
        src/bilevel/optimizers/MinMaxAugmentedLagrangian/Problem.cpp
        src/bilevel/optimizers/MinMaxAugmentedLagrangian/Optimizers_MinMax_AugmentedLagrangian.cpp
        include/idol/mixed-integer/optimizers/wrappers/JuMP/JuMP.h
        include/idol/mixed-integer/optimizers/wrappers/JuMP/Optimizers_JuMP.h
        include/idol/mixed-integer/optimizers/wrappers/JuMP/Optimizers_Coluna.h
        src/mixed-integer/optimizers/wrappers/JuMP/JuMP.cpp
        src/mixed-integer/optimizers/wrappers/JuMP/Optimizers_JuMP.cpp
        src/mixed-integer/optimizers/wrappers/JuMP/Optimizers_Coluna.cpp
        include/idol/mixed-integer/optimizers/branch-and-bound/nodes/NodeWithCGInfo.h
        src/mixed-integer/optimizers/branch-and-bound/nodes/NodeWithCGInfo.cpp
        include/idol/mixed-integer/optimizers/wrappers/GLPK/headers/header_glpk.h
        include/idol/mixed-integer/optimizers/wrappers/HiGHS/headers/header_c_api.h
        include/idol/mixed-integer/optimizers/wrappers/HiGHS/headers/header_HighsCallbacktruct.h
        include/idol/mixed-integer/optimizers/wrappers/HiGHS/headers/header_HighsInt.h
        include/idol/mixed-integer/optimizers/wrappers/HiGHS/headers/header_HConfig.h
        include/idol/mixed-integer/optimizers/wrappers/HiGHS/headers/header_HConst.h
        include/idol/mixed-integer/optimizers/wrappers/Gurobi/headers/header_gurobi.h
        include/idol/robust/modeling/read_from_file.h
        include/idol/robust/modeling/deduce_second_stage_bounds.h
        src/robust/modeling/deduce_second_stage_bounds.cpp
        src/robust/modeling/read_from_file.cpp
        include/idol/robust/optimizers/column-and-constraint-generation/separation/Separation.h
        include/idol/robust/optimizers/column-and-constraint-generation/separation/OptimalitySeparation.h
        src/robust/optimizers/column-and-constraint-generation/separation/OptimalitySeparation.cpp
        src/robust/optimizers/column-and-constraint-generation/separation/CVCCGSeparation.cpp
        src/robust/optimizers/column-and-constraint-generation/separation/ADMSeparation.cpp
        src/robust/optimizers/column-and-constraint-generation/separation/Separation.cpp
        include/idol/robust/optimizers/column-and-constraint-generation/separation/UnifiedSeparation.h
        src/robust/optimizers/column-and-constraint-generation/separation/UnifiedSeparation.cpp
        include/idol/robust/optimizers/column-and-constraint-generation/separation/FeasibilitySeparation.h
        src/robust/optimizers/column-and-constraint-generation/separation/FeasibilitySeparation.cpp
        include/idol/robust/optimizers/column-and-constraint-generation/master-strategies/MasterStrategy.h
        src/robust/optimizers/column-and-constraint-generation/master-strategies/MasterStrategy.cpp
        include/idol/robust/optimizers/column-and-constraint-generation/master-strategies/Standard.h
        include/idol/robust/optimizers/column-and-constraint-generation/master-strategies/InexactMaster.h
        src/robust/optimizers/column-and-constraint-generation/master-strategies/InexactMaster.cpp
        include/idol/robust/optimizers/column-and-constraint-generation/scenario-strategies/ScenarioStrategy.h
        src/robust/optimizers/column-and-constraint-generation/scenario-strategies/ScenarioStrategy.cpp
        include/idol/robust/optimizers/column-and-constraint-generation/scenario-strategies/RecourseCopies.h
        include/idol/robust/optimizers/column-and-constraint-generation/scenario-strategies/BendersCuts.h
        src/robust/optimizers/column-and-constraint-generation/scenario-strategies/BendersCuts.cpp
        include/idol/robust/optimizers/column-and-constraint-generation/separation/BendersSeparation.h
        src/robust/optimizers/column-and-constraint-generation/separation/BendersSeparation.cpp
        include/idol/mixed-integer/optimizers/callbacks/cutting-planes/CglCutCallback.h
        include/idol/mixed-integer/optimizers/callbacks/cutting-planes/OsiIdolCglSolverInterface.h
        include/idol/mixed-integer/optimizers/callbacks/cutting-planes/CutFamily.h
        src/mixed-integer/optimizers/callbacks/cutting-planes/CutFamily.cpp
        include/idol/mixed-integer/optimizers/callbacks/heuristics/LocalMIP.h
        src/mixed-integer/optimizers/callbacks/heuristics/LocalMIP.cpp
        include/idol/mixed-integer/optimizers/branch-and-bound/CutPool.h
        src/mixed-integer/optimizers/branch-and-bound/CutPool.cpp
        include/idol/mixed-integer/optimizers/presolve/Presolve.h
        include/idol/mixed-integer/optimizers/presolve/AbstractPresolver.h
        include/idol/mixed-integer/optimizers/presolve/OneRowBoundTightening.h
        src/mixed-integer/optimizers/presolve/Presolve.cpp
        src/mixed-integer/optimizers/presolve/OneRowBoundTightening.cpp
        include/idol/mixed-integer/optimizers/presolve/BoundRounding.h
        src/mixed-integer/optimizers/presolve/BoundRounding.cpp
        src/mixed-integer/optimizers/presolve/AbstractPresolver.cpp
        src/mixed-integer/optimizers/presolve/VariableFixing.cpp
        include/idol/mixed-integer/optimizers/presolve/VariableFixing.h
        include/idol/mixed-integer/optimizers/presolve/OptimalityBoundTightening.h
        src/mixed-integer/optimizers/presolve/OptimalityBoundTightening.cpp
        include/idol/general/utils/Queue.h
        src/mixed-integer/general/OptimizerFactory.cpp
        include/idol/robust/optimizers/k-adaptability/Formulation.h
        include/idol/robust/optimizers/k-adaptability/Separation.h
        include/idol/robust/optimizers/k-adaptability/ScenarioBranching.h
        include/idol/robust/optimizers/k-adaptability/InitialSolution.h
        include/idol/robust/optimizers/k-adaptability/CplexBranchAndCut.h
        include/idol/robust/optimizers/k-adaptability/KAdaptabilityBranchAndBound.h
        include/idol/robust/optimizers/k-adaptability/Optimizers_KAdaptabilityBranchAndBound.h
        src/robust/optimizers/k-adaptability/Formulation.cpp
        src/robust/optimizers/k-adaptability/Separation.cpp
        src/robust/optimizers/k-adaptability/CplexBranchAndCut.cpp
        src/robust/optimizers/k-adaptability/KAdaptabilityBranchAndBound.cpp
        include/idol/robust/optimizers/critical-value-column-and-constraint-generation/CriticalValueColumnAndConstraintGeneration.h
        src/robust/optimizers/critical-value-column-and-constraint-generation/CriticalValueColumnAndConstraintGeneration.cpp
        include/idol/robust/optimizers/critical-value-column-and-constraint-generation/Optimizers_CriticalValueColumnAndConstraintGeneration.h
        src/robust/optimizers/critical-value-column-and-constraint-generation/Optimizers_CriticalValueColumnAndConstraintGeneration.cpp
        include/idol/robust/optimizers/critical-value-column-and-constraint-generation/Formulation.h
        src/robust/optimizers/critical-value-column-and-constraint-generation/Formulation.cpp
        include/idol/bilevel/problems/counterfactual/Counterfactual_Instance.h
        src/bilevel/problems/Counterfactual_Instance.cpp
        include/idol/bilevel/optimizers/PADM/PADM.h
        include/idol/bilevel/optimizers/PADM/Optimizers_PADM.h
        src/bilevel/optimizers/PADM/PADM.cpp
        src/bilevel/optimizers/PADM/Optimizers_PADM.cpp
        include/idol/robust/optimizers/convexification/Convexification.h
        include/idol/robust/optimizers/convexification/Optimizers_Convexification.h
        src/robust/optimizers/convexification/Convexification.cpp
        src/robust/optimizers/convexification/Optimizers_Convexification.cpp
        include/idol/general/optimizers/LambdaOptimizer/LambdaContext.h
        include/idol/general/optimizers/LambdaOptimizer/LambdaOptimizer.h
        include/idol/general/optimizers/LambdaOptimizer/Optimizers_LambdaOptimizer.h
        src/general/optimizers/LambdaOptimizer/LambdaOptimizer.cpp
        src/general/optimizers/LambdaOptimizer/Optimizers_LambdaOptimizer.cpp
        include/idol/robust/optimizers/bilevel-based-branch-and-bound/MaxMinRelaxation.h
        src/robust/optimizers/bilevel-based-branch-and-bound/MaxMinRelaxation.cpp
        include/idol/robust/optimizers/bilevel-based-branch-and-bound/Optimizers_MaxMinRelaxation.h
        src/robust/optimizers/bilevel-based-branch-and-bound/Optimizers_MaxMinRelaxation.cpp
        include/idol/robust/optimizers/bilevel-based-branch-and-bound/MaxMinBranching.h
        include/idol/robust/optimizers/bilevel-based-branch-and-bound/DantzigWolfe.h
        include/idol/robust/optimizers/bilevel-based-branch-and-bound/MaxMinHeuristics.h
        src/robust/optimizers/bilevel-based-branch-and-bound/DantzigWolfe.cpp
        include/idol/robust/optimizers/bilevel-based-branch-and-bound/LagrangianCutGeneration.h
        src/robust/optimizers/bilevel-based-branch-and-bound/LagrangianCutGeneration.cpp
        include/idol/robust/optimizers/RobustOptimizerInterface.h
        include/idol/mixed-integer/optimizers/presolve/StandardScaling.h
        src/mixed-integer/optimizers/presolve/StandardScaling.cpp
)

target_link_libraries(idol PRIVATE dl)

if (APPLE)
    message("Apple detected, OpenMP will not be used.")
elseif (NOT APPLE)
    find_package(OpenMP REQUIRED)
    target_link_libraries(idol PUBLIC OpenMP::OpenMP_CXX)
endif ()

target_compile_definitions(idol PUBLIC IDOL_VERSION="${PROJECT_VERSION}")

function(set_DIR_variable PREFIX)
    string(TOUPPER "${PREFIX}" PREFIX_UPPER)
    set(VAR_NAME "${PREFIX_UPPER}_DIR")
    set(ENV_NAME "${PREFIX_UPPER}_HOME")

    if(NOT DEFINED ${VAR_NAME} OR "${${VAR_NAME}}" STREQUAL "")
        set(${VAR_NAME} "$ENV{${ENV_NAME}}" CACHE STRING "Path to ${PREFIX}")
    else()
        set(${VAR_NAME} "${${VAR_NAME}}" CACHE STRING "Path to ${PREFIX}")
    endif()
endfunction()

set(USE_ROOT OFF CACHE BOOL "Build idol with ROOT for plotting capabilities (https://root.cern/)")
if (${USE_ROOT})

    find_package(ROOT REQUIRED)
    target_link_libraries(idol PUBLIC ROOT::Core ROOT::Gpad ROOT::Graf)
    target_compile_definitions(idol PUBLIC IDOL_USE_ROOT)
    unset(ROOT_DIR)
    unset(ROOT_rootdraw_CMD)
    unset(ROOT_genmap_CMD)

endif()

set(USE_TSL OFF CACHE BOOL "Build idol with TSL for hash maps (https://github.com/Tessil/ordered-map and https://github.com/Tessil/sparse-map)")
set_DIR_variable(tsl_sparse_map)
set_DIR_variable(tsl_ordered)
if (${USE_TSL})

    find_package(TSL REQUIRED)
    target_link_libraries(idol PUBLIC tsl)
    target_compile_definitions(idol PUBLIC IDOL_USE_TSL)

endif ()

set(USE_ROBINHOOD OFF CACHE BOOL "Build idol with Robinhood for hash maps (https://github.com/martinus/robin-hood-hashing)")
set_DIR_variable(RobinHood)
if (${USE_ROBINHOOD})

    find_package(ROBINHOOD REQUIRED)
    target_link_libraries(idol PUBLIC robin_hood)
    target_compile_definitions(idol PUBLIC IDOL_USE_ROBINHOOD)

endif()

list(APPEND AVAILABLE_MILP_SOLVERS "Cplex")
target_link_libraries(idol PRIVATE ${CMAKE_DL_LIBS})

#######################
## LOCAL-MIP LIBRARY ##
#######################

set_DIR_variable(local_mip)
set(SHIP_LOCAL_MIP OFF)

set(USE_LOCAL_MIP OFF CACHE BOOL "Build idol with Local-MIP (https://local-mip.github.io/)")
if (${USE_LOCAL_MIP})

    find_package(LocalMIP REQUIRED)
    target_link_libraries(idol PUBLIC local_mip)
    target_compile_definitions(idol PUBLIC IDOL_USE_LOCAL_MIP)

endif ()

#######################
## COIN-OR LIBRARIES ##
#######################

set_DIR_variable(coin_or)
set(SHIP_COIN_OR OFF)

set(USE_OSI_SYMPHONY OFF CACHE BOOL "Build idol with SYMPHONY (https://projects.coin-or.org/SYMPHONY)")
if (${USE_OSI_SYMPHONY})

    find_package(SYMPHONY REQUIRED)
    set(USE_OSI ON)
    target_link_libraries(idol PUBLIC symphony)
    target_compile_definitions(idol PUBLIC IDOL_USE_OSI_SYMPHONY)
    list(APPEND AVAILABLE_MILP_SOLVERS "OsiSymphony")

    set(SHIP_COIN_OR ON)

endif()

set(USE_MIBS OFF CACHE BOOL "Build idol with MibS (https://github.com/coin-or/MibS)")
if (${USE_MIBS})

    find_package(ALPS REQUIRED)
    find_package(BCPS REQUIRED)
    find_package(BLIS REQUIRED)
    find_package(MIBS REQUIRED)
    set(USE_CGL ON)
    set(USE_OSI_CLP ON)
    set(USE_OSI ON)
    target_link_libraries(idol PUBLIC alps bcps blis mibs)

    target_compile_definitions(idol PUBLIC IDOL_USE_MIBS)

    list(APPEND AVAILABLE_BILEVEL_SOLVERS "MibS")
    set(SHIP_COIN_OR ON)

endif()

set(USE_CGL OFF CACHE BOOL "Build idol with OsiClp (https://projects.coin-or.org/OsiClp)")
if (${USE_CGL})

    find_package(CGL REQUIRED)
    target_link_libraries(idol PUBLIC cgl)
    target_compile_definitions(idol PUBLIC IDOL_USE_CGL)
    set(USE_OSI ON)
    set(SHIP_COIN_OR ON)

endif ()

set(USE_OSI_CLP OFF CACHE BOOL "Build idol with OsiClp (https://projects.coin-or.org/OsiClp)")
if (${USE_OSI_CLP})

    find_package(CLP REQUIRED)
    set(USE_OSI ON)
    target_link_libraries(idol PUBLIC clp)
    target_compile_definitions(idol PUBLIC IDOL_USE_OSI_CLP)
    list(APPEND AVAILABLE_MILP_SOLVERS "OsiClp")

    set(SHIP_COIN_OR ON)

endif()

set(USE_OSI OFF CACHE BOOL "Build idol with Osi (https://projects.coin-or.org/Osi)")
if (${USE_OSI})

    find_package(COINUTILS REQUIRED)
    find_package(OSI REQUIRED)

    target_link_libraries(idol PUBLIC osi coinUtils)
    target_compile_definitions(idol PUBLIC IDOL_USE_OSI)

    set(SHIP_COIN_OR ON)

endif()

set(USE_JULIA OFF CACHE BOOL "Build idol with Julia (https://julialang.org)")
set_DIR_variable(Julia)
if (${USE_JULIA})

    find_package(Julia REQUIRED)
    target_link_libraries(idol PUBLIC julia)
    target_compile_definitions(idol PUBLIC IDOL_USE_JULIA)
    list(APPEND AVAILABLE_MILP_SOLVERS "JuMP")

endif()

add_custom_command(TARGET idol POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_directory
    ${CMAKE_CURRENT_SOURCE_DIR}/include/idol/mixed-integer/optimizers/wrappers/JuMP/module
    $<TARGET_FILE_DIR:idol>/julia
)

set(AVAILABLE_MILP_SOLVERS "${AVAILABLE_MILP_SOLVERS}" PARENT_SCOPE)
set(AVAILABLE_BILEVEL_SOLVERS "${AVAILABLE_BILEVEL_SOLVERS}" PARENT_SCOPE)

if (${WITH_PROFILING})
    target_compile_options(idol PRIVATE -pg)
endif()

# "Compile" the Julia module code
execute_process(
        COMMAND base64 INPUT_FILE "${idol_SOURCE_DIR}/lib/include/idol/mixed-integer/optimizers/wrappers/JuMP/module/JuMP.jl"
        OUTPUT_VARIABLE IDOL_JUMP_MODULE_BASE64
        OUTPUT_STRIP_TRAILING_WHITESPACE
)
string(REPLACE "\n" "\\\n" IDOL_JUMP_MODULE_BASE64 "${IDOL_JUMP_MODULE_BASE64}")
execute_process(
        COMMAND base64 INPUT_FILE "${idol_SOURCE_DIR}/lib/include/idol/mixed-integer/optimizers/wrappers/JuMP/module/Coluna.jl"
        OUTPUT_VARIABLE IDOL_COLUNA_MODULE_BASE64
        OUTPUT_STRIP_TRAILING_WHITESPACE
)
string(REPLACE "\n" "\\\n" IDOL_COLUNA_MODULE_BASE64 "${IDOL_COLUNA_MODULE_BASE64}")
configure_file(include/idol/mixed-integer/optimizers/wrappers/JuMP/module/module.h.in ${idol_SOURCE_DIR}/lib/include/idol/mixed-integer/optimizers/wrappers/JuMP/module/module.h @ONLY)

target_include_directories(
        idol
        PUBLIC
        $<INSTALL_INTERFACE:include>
        $<BUILD_INTERFACE:${idol_SOURCE_DIR}/lib/include>
)

install(DIRECTORY "${idol_SOURCE_DIR}/lib/include/"
        DESTINATION include
        FILES_MATCHING
        PATTERN "*.h"
)

install(TARGETS idol
        EXPORT idol_targets
        LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
        ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
        RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
        INCLUDES DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}
        PUBLIC_HEADER DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}
)

if (${SHIP_LOCAL_MIP})
    install(
            DIRECTORY ${LOCAL_MIP_DIR}/build/
            DESTINATION ${CMAKE_INSTALL_LIBDIR}
            FILES_MATCHING
            PATTERN *.so*
            PATTERN *.a*
            PATTERN *.dylib*
    )
endif ()

if (${SHIP_COIN_OR})
    install(
            DIRECTORY ${COIN_OR_DIR}/lib/
            DESTINATION ${CMAKE_INSTALL_LIBDIR}
            FILES_MATCHING
            PATTERN *.so*
            PATTERN *.a*
            PATTERN *.dylib*
    )
endif ()

include(CMakePackageConfigHelpers)
write_basic_package_version_file(
        idolConfigVersion.cmake
        VERSION ${CMAKE_PROJECT_VERSION}
        COMPATIBILITY AnyNewerVersion
)

install(EXPORT idol_targets
        FILE idolTargets.cmake
        DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/idol
        )

configure_file(idolConfig.cmake.in idolConfig.cmake @ONLY)

install(FILES
        "${CMAKE_CURRENT_BINARY_DIR}/idolConfig.cmake"
        "${CMAKE_CURRENT_BINARY_DIR}/idolConfigVersion.cmake"
        "${idol_SOURCE_DIR}/lib/include/idol/mixed-integer/optimizers/wrappers/JuMP/module/module.h"
        DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/idol
        )

install(DIRECTORY "${idol_SOURCE_DIR}/cmake/"
        DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/idol
        FILES_MATCHING PATTERN "Find*.cmake")

file(WRITE "${CMAKE_BINARY_DIR}/IDOL_VERSION" "${PROJECT_VERSION}")
