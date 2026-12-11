---
name: prepare-hpc-validation
description: Prepare an independent external HPC campaign handoff for scientific validation of a specific idol revision.
---

# Prepare HPC validation

Campaigns live in a separate repository. Do not submit jobs or build campaign infrastructure in idol without authorization.

Specify candidate and baseline revisions, dirty-tree state, build and solver versions, configuration, seeds and resource limits. Select independent instance sources covering representative, boundary and difficult cases. Define independent original-space feasibility, objective, bound, status and certificate checks; a matching objective alone is insufficient.

Agree on campaign-specific acceptance criteria before execution. Preserve instance checksums, raw logs, reference provenance, run IDs, exit codes, resource usage and algorithm metrics. Distinguish timeout, unsupported and inconclusive results from passes. Hand off a run matrix and output schema. Report validation as pending until external results for the stated revision are reviewed.
