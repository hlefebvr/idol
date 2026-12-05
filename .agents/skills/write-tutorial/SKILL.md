---
name: write-tutorial
description: Write or complete mathematical optimization tutorials for idol's C++ library and CLI, with concise mathematics, verified examples, references, and Doxygen conventions.
---

# Write an idol tutorial

Read `TODO-WEBSITE.txt`, the current page, nearby tutorials, public headers and actual examples. Write for optimization researchers with basic C++ knowledge; introduce specialized methods before using their terminology. Preserve existing page IDs, navigation and useful material. For a substantial algorithm tutorial, agree on the outline with the maintainer first.

State the learning goal, original mathematical model, assumptions and algorithmic transformation. Keep notation and a running example consistent. Explain why each component is needed, and distinguish feasible points, valid bounds, certificates and stopping reasons. Verify numerical examples and scientific references; respect the Vanderbeck gate for the branch-and-price tutorial.

Show a complete minimal example before detailed snippets. Use current idol APIs, meaningful names, explicit solver capabilities and status checks. Register example source/input with existing conventions. For CLI material, check commands against the current parser and provide small input files and expected qualitative output.

Follow existing Doxygen Markdown IDs, links, math markup and navigation. Build docs and compile/run examples where possible; inspect rendering when relevant. Report unverified outputs or missing tools. If documentation reveals a library defect, report a small reproduction separately.
