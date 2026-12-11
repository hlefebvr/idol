# idol — development skill index

Read `AGENTS.md` before working. For a substantial task, choose the skill that matches the work and read its `SKILL.md`. Add another skill only when a distinct part of the task needs it. External HPC validation has its own skill and is not a routine implementation step.

The canonical skills live in `.agents/skills/`. Run `python3 scripts/check_agent_skills.py --sync` after editing them to update the Claude copies.

| Skill | Use for |
|---|---|
| `implement-optimizer` | Complete algorithms and factories |
| `implement-solver-wrapper` | External solver adapters |
| `implement-reformulation` | Mathematical model transformations |
| `implement-strategy` | Branching, pricing, callbacks and similar strategies |
| `debug-optimizer` | Wrong results, crashes and regressions |
| `review-mathematical-correctness` | Independent mathematical audit |
| `test-optimizer-interoperability` | Composition, cloning, edits and backend substitution |
| `measure-performance` | Profiling and measured optimization |
| `document-feature` | API and feature documentation |
| `write-tutorial` | C++ and CLI tutorials |
| `prepare-hpc-validation` | External scientific campaign handoff |
