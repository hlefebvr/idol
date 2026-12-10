---
name: write-tutorial
description: Write or revise idol C++ library and CLI tutorials to research-grade quality, with concise mathematics, compiled examples, and Doxygen conventions.
---

# Write an idol tutorial

Target: documentation at the level of an applied-mathematics publication, readable by optimization researchers and PhD students. Read `TODO-WEBSITE.txt`, the page under revision, nearby tutorials, the current public headers and actual example sources before touching anything. Preserve existing page IDs, navigation and useful material. For a substantial algorithm tutorial, agree on an outline with the maintainer first.

The reference template is `docs/website/pages/lib/tutorials/milp/basics.md`. Every revised page follows its structure: opening (purpose and scope) → *A First X* (formulation, data if any, expected optimum) → *The idol Program* (a complete runnable program followed by its printed output) → walk-through subsections (one per concept, with code snippets illustrating the API) → *Next Steps* (links to related pages). Deviate from this structure only for pure reference pages that have no running example.

## Voice and style

- First-person plural *we*, confident declarative, minimal hedging. Direct and pedagogical: tell the reader what they need to use the library. No meta-prefaces (`In this tutorial we will…`, `Let's walk through…`), no narration of the author's plan, no filler like `the mechanics outlined above take care of the rest`.
- Introduce named concepts technically from the start. The audience knows what a MILP, dual, Farkas certificate, and valid bound are.
- Each section opens with a math definition or stated contract, then the C++ construct. Code blocks illustrate, they do not introduce.
- **Break long openings.** The first paragraph of a page or section is read cold. If it tries to cover more than one idea, split it into separate paragraphs (what the thing is / what this page covers / prerequisites and references). A blank line in Markdown is a paragraph break; use it.
- **Do not use symbols in prose.** Arrows (`⇒`, `→`), "iff", shorthand math outside `\f$ … \f$` delimiters, and the like belong in equations, not in sentences. Write "if ..., the node is pruned" rather than "infeasible ⇒ prune".
- Short paragraphs. Academic tone — the reader is a peer, not a beginner being walked through.
- Named cross-references (`\ref`, `\subpage`) rather than inline "see below"/"as we saw above".

## Scope and structure

- A tutorial page beyond ~800 lines, or one that mixes a getting-started walkthrough with reference material, is a split candidate. The typical split is *basics* (getting started) + *modeling* (reference) + *optimizers* (solve, results, custom extensions). Preserve the top-level page ID so existing cards keep working.
- State the learning goal, the original mathematical model, assumptions, and algorithmic transformation. Distinguish feasible points, valid bounds, certificates and stopping reasons. Keep notation and a running example consistent within a page.
- Running example is per-tutorial and small unless the method requires a nontrivial structure (decomposition, bilevel, robust). No shared storyline across tutorials unless maintainer-approved.
- For CLI material, check commands against the current parser and provide small input files and expected qualitative output.

## Mathematical correctness

- Every definition the tutorial gives (gap formula, bound convention, scoring function, scaling convention, etc.) must match the implementation verbatim. Grep the actual headers before writing a formula; cite the file/line in your review report.
- Never fabricate a numeric example or a trace. Either run the code and report the actual output, or frame the illustration as a *schematic* / *snapshot* and say so in the surrounding prose.
- When the math on a page disagrees with the implementation, the fix might belong in the library: discuss with the maintainer rather than silently align the tutorial to incorrect code.

## Code snippets must compile

- Every `cpp` block uses current public APIs. Do not guess signatures — grep the actual header.
- `Model` has a private copy constructor and a public move constructor. Functions returning a local `Model` write `return std::move(result);` to make intent explicit.
- `Ctr` is not default-constructible. A vector of constraints is built with `std::vector<Ctr> v; v.reserve(n); for (...) v.push_back(model.add_ctr(...));`, never `std::vector<Ctr> v(n)` followed by assignment.
- Before finalizing a page, drop every `cpp` snippet into a scratch file at `/tmp/idol-docs-verify.cpp`, wrap partial snippets in free functions to give them context, include the relevant idol headers, and syntax-check with the same flags the examples use. Example invocation (adapt paths from `cmake-build-debug/compile_commands.json`):
  ```
  /usr/bin/c++ -DIDOL_USE_CGL -DIDOL_USE_LOCAL_MIP -DIDOL_USE_MIBS -DIDOL_USE_OSI \
    -DIDOL_USE_OSI_CLP -DIDOL_USE_OSI_SYMPHONY -DIDOL_VERSION=\"X.Y.Z\" \
    -I.../lib/include -isystem .../Local-MIP/src -isystem .../coin-or/dist/include/coin \
    -std=gnu++20 -fsyntax-only /tmp/idol-docs-verify.cpp
  ```
  The verify file is not committed. Keep snippets syntactically self-contained; illustrative method-signature bullets (`model.has_optimizer();`) are acceptable as long as they use real signatures.
- Numerical examples (objective values, solution coordinates) are checked, not guessed. If a tool is unavailable, say so explicitly rather than invent.

## Doxygen conventions

- Use `\page`, `\section`, `\subsection`, `\tableofcontents`, `\ref`, `\subpage`. For math, `\f[ … \f]` for display and `\f$ … \f$` for inline; do not emit bare `\infty`, `\text`, `\mathcal`, `\min_`, `\in`, `\notin`, `\mathbb`, `\max_`, `\sum_`, `\Omega`, etc. outside math delimiters — Doxygen flags them as unknown commands. Convert legacy `\\( … \\)` inline-math markers to `\f$ … \f$`.
- For auto-sizing brackets around multi-line follower problems, prefer `\left\{ … \right\}` to fixed-size `\Big\{ … \Big\}`.
- `\subsection` requires an enclosing `\section`; using `\subsection` at the top of a page produces a warning. In a short page that only lists tables or cards, use `\section` for the top-level headings.
- Build the site from `docs/website/` with `doxygen Doxyfile.in` and grep warnings restricted to the files touched. Pre-existing warnings on unrelated pages are not blockers but must not grow.
- Before a split, `grep -rn "page_id" docs/website/pages/` to find external references; keep top-level IDs stable.

## Diagrams

- The Doxyfile is configured with `HAVE_DOT = YES` and all auto-generated class/include/directory graphs disabled, so only inline `\dot … \enddot` blocks appear. SVG output and interactive pan/zoom are enabled; the background is transparent so diagrams blend with any card.
- Use the idol palette: primary `#2f42ff`, dark `#1a2ecc`, light accent `#c7d2fe`, very-light background `#eef2ff`, mid background `#f8faff`, muted `#94a3b8`/`#64748b` for pruned/inactive nodes, gray fill `#e5e7eb` for pruned nodes with dashed border, text `#1e293b`. Root nodes get the darker fill; the incumbent gets `#c7d2fe` with a double-weight border; pruned nodes are dashed with the muted palette; active/queued nodes are outlined with no fill.
- Node labels inside dot graphs are short identifiers (numbers or single names). State text goes in `xlabel="..."` so the layout engine places it outside the node, not in the label text.
- **Never claim a diagram reflects a specific run unless that run was actually executed and the diagram was built from its real trace.** A diagram meant to illustrate concepts (fathoming, incumbent, branching outcomes) must be framed as a schematic, and the surrounding prose must say so.

## Example blocks (green)

- Pedagogical mid-text examples live in a green admonition styled by the `.example` class in `docs/website/_static/doxygen-extra.css` (same shape as the existing `.warning` and `.info` boxes).
- Open and close the block with `\htmlonly` escapes so the Doxygen Markdown processor does not re-wrap every paragraph in its own container:

  ```
  \htmlonly
  <div class="example">
  <div class="example-title">Example</div>
  \endhtmlonly

  Prose, formulas, and `\dot` diagrams here.

  \htmlonly
  </div>
  \endhtmlonly
  ```

- The title is just `Example` — not `Example — Mid-search snapshot` or similar illustrative subtitles.

## Workflow

1. Inventory current content (`grep -nE "^(##|\\\\section|\\\\subsection)" file.md`).
2. Agree on structure with the maintainer when splitting or redesigning a page.
3. Write one page, compile-check its snippets, Doxygen-build, hand over for review.
4. Apply feedback, then move to the next page. Do not batch several unreviewed pages.
5. Report exact commands run, which snippets compile-checked, and anything unverified (commercial solver not available, numerics not re-run, etc.).

## Skill updates

- Do not edit this skill after each individual piece of feedback during a revision cycle. Collect lessons in persistent memory and amend the skill only at an explicit end-of-cycle approval, or when the maintainer asks.
