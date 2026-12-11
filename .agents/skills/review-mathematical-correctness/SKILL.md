---
name: review-mathematical-correctness
description: Audit mathematical validity, numerical behavior, termination, statuses, bounds and exactness of optimization code.
---

# Review mathematical correctness

Review independently of the author's explanation. State the claimed guarantee and its assumptions; trace original and derived models, objective sense, constants and recovery.

For each incumbent, verify original-space feasibility. For each bound, derive its validity. Check pruning, convergence, infeasibility and unboundedness proofs, including missing certificates and early limits. Inspect tolerances, infinity sentinels, scaling and crossed bounds.

For branch-and-price check pricing certification, Farkas pricing, branch/cut validity and column reuse. For robust methods check complete separation and recourse. For bilevel methods check follower optimality and declared semantics.

Seek a small counterexample or independent oracle. Report findings by severity with the violated invariant, location, evidence and suggested regression; state what remains unverified.
