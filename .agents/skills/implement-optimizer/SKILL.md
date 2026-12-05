---
name: implement-optimizer
description: Implement or modify a complete idol optimizer and its factory, including lifecycle, composition and mathematical contracts.
---

# Implement optimizer

1. Inspect the base `Optimizer`, `Algorithm` and `OptimizerFactory` APIs and a structurally similar implementation. Read the mathematical reference when available.
2. Specify problem class, sense, assumptions, input description, exactness, valid bounds, termination and child capabilities before coding.
3. Put configuration in a cloneable factory and mutable execution state in the model-bound optimizer. Inject child factories and strategies; check ownership, copying and temporary lifetimes.
4. Keep the main algorithm in mathematical order. Map derived objects and results to the parent model. Implement relevant build/update hooks, invalidation and repeated-solve behavior.
5. Check status, reason, primal, bound and certificate semantics at limits and failures. Add focused tests for the mathematical contract, unsupported capabilities, factory reuse and edits.

Report the contract, API changes, validation and remaining limitations.
