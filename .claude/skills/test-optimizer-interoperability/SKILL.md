---
name: test-optimizer-interoperability
description: Test optimizer composition, factory cloning, parameter propagation, incremental model updates and solver substitution.
---

# Test optimizer interoperability

Select compatible backends by required capability. Test the optimizer alone and nested under a parent, comparing with an analytic result or independent formulation.

Test factory cloning, separate instances, temporary configuration lifetimes and parameter precedence. Compare repeated solves and supported model edits with freshly built equivalent models. Verify unsupported operations fail clearly and result queries are invalidated after edits. Exercise resource limits, early termination, statuses and available certificates.

Inspect CTest registration rather than assuming compilation runs tests. Report exact commands, test counts, skipped backends and failures; distinguish local and external validation.
