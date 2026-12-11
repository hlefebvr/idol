---
name: implement-reformulation
description: Implement or change a mathematical transformation, relaxation, dualization or reformulation.
---

# Implement reformulation

Derive the original and transformed models, stating assumptions, objective sense and whether the relationship is equivalence, relaxation, restriction or heuristic. Prove the bound direction and account for constants, domains, empty cases, infeasibility and unboundedness. Justify every finite big-M bound; state bilevel follower or robust recourse semantics where relevant.

Preserve identity of unchanged objects in the same `Env`, map introduced objects explicitly, and leave the parent model unchanged unless requested. Define recovery of original-space solutions and any valid certificates or bounds. If the component solves the transformed model, expose its solver through a factory.

Test against an independent formulation or analytic cases, including boundary assumptions, nonzero constants, both objective senses and unsupported inputs. Verify recovered feasibility and bound direction.
