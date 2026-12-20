Regression fixture from `idol-instances/robust/collection/mkp_Lefebvre_et_al_2024/instance_mkp_N10_K2_H100_A50__2`,
using the `uncertain_rhs` model and `budgeted-2` uncertainty set.

With `--algorithm BBBB --separation CVCCG`, the consensus callback reads the node optimizer's uncertainty point after
critical-value CCG has added a cut to its master. The master has no live results at that point, so the node optimizer
must return its saved last-solved point. The optimum is -3126.
