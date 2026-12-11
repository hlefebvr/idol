---
name: implement-strategy
description: Add or modify interchangeable algorithm strategies, callbacks, branching, pricing, stabilization or separation.
---

# Implement strategy

Find the existing extension point and runtime invocation site. Define inputs, legal actions, ownership, reset behavior and whether output is heuristic or certifying. Keep factory configuration separate from runtime state; clone without sharing unintended mutable state. Do not retain node, model or solution references beyond their valid lifetime.

Check the strategy's mathematical obligation: branching covers the feasible set, cuts are valid, pruning uses valid bounds, pricing uses correct reduced costs, and separation certifies only when complete. Respect callback context, resources and parent guarantees.

Test empty and limit outcomes, reset/reuse, and integration with the parent algorithm and an existing strategy. Report unsupported contexts.
