---
name: measure-performance
description: Profile and measure a performance bottleneck before adding complexity to idol.
---

# Measure performance

Define a representative workload, baseline revision, correctness check and metric. Profile before editing; separate solver time from framework overhead and inspect repeated construction, updates, copies and allocations.

Compare the smallest candidate change against the baseline with identical build flags, solver settings, hardware, instances, seeds and resource limits. Repeat noisy measurements. Report absolute and relative effects, variation, memory and correctness. Keep the clearer code if the benefit does not justify added complexity; use an external campaign for broad performance claims.
