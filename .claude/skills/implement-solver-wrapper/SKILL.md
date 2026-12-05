---
name: implement-solver-wrapper
description: Add or change an external solver adapter, translating model operations, parameters, status and certificates.
---

# Implement solver wrapper

Read the installed solver's API and a neighboring idol wrapper. Record supported model classes, edits, callbacks, parameters, primal/dual information, rays and Farkas certificates; reject unsupported operations explicitly. Keep optional solver dependencies optional.

Translate model-local identities, objective constants, signs, senses, bounds and types exactly. Maintain native handles and index mappings across updates/removals with exception-safe ownership. Map solver status and reason separately, checking availability of incumbents, bounds and certificates before returning them.

Run common LP/MIP wrapper tests for both senses, constants, limits, infeasibility, unboundedness, edits, repeated solves and callbacks that the backend supports. Compare small results with an independent reference. Report solver version, build options and unavailable capabilities.
