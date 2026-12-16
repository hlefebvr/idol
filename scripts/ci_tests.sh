#!/usr/bin/env bash
#
# The tests of each CI job (.github/workflows/tests.yml), by theme: the one place that says which job runs which test.
#
#   scripts/ci_tests.sh <theme> <build-dir>   runs the tests of a theme (fails if the theme has no test)
#   scripts/ci_tests.sh check <build-dir>     checks that every registered test belongs to exactly one theme
#   scripts/ci_tests.sh list                  lists the themes
#
# A theme is a test-name regex to include and, optionally, one to exclude. Tests for commercial solvers (label
# commercial-solver) and for solvers that CI does not install (label Beers) are not run in CI.
#
set -euo pipefail

THEMES=(
  # name               include                                         exclude ('-': none)
  'modeling            ^modeling\.                                     -'
  'wrapper-GLPK        ^wrapper\.GLPK\.                                -'
  'wrapper-HiGHS       ^wrapper\.HiGHS\.                               -'
  'wrapper-OsiClp      ^wrapper\.(OsiClp|Osi)\.                        -'
  'wrapper-SCIP        ^wrapper\.SCIP\.                                -'
  'branch-and-bound    ^bab\.                                          -'
  'branch-and-price    ^(bap|cg)\.                                     -'
  'padm                ^padm\.                                         -'
  'bilevel-lp          ^(bilevel|kkt|strong_duality)\.                  ^bilevel\.wrapper\.MibS$'
  'bilevel-mibs        ^(bilevel\.wrapper\.MibS|robust\.ccg\.MibS)$     -'
  'robust              ^robust\.                                        ^robust\.ccg\.MibS$'
)

NOT_IN_CI_LABELS="commercial-solver|Beers"

theme_field() { # theme_field <name> <1:include|2:exclude>
  local entry
  for entry in "${THEMES[@]}"; do
    read -r name include exclude <<< "$entry"
    if [[ "$name" == "$1" ]]; then
      if [[ "$2" == 1 ]]; then echo "$include"; else echo "$exclude"; fi
      return 0
    fi
  done
  echo "Unknown theme: $1 (see: $0 list)" >&2
  exit 2
}

case "${1:-}" in

  list)
    for entry in "${THEMES[@]}"; do read -r name _ <<< "$entry"; echo "$name"; done
    ;;

  check)
    build_dir="${2:?build directory}"
    themes_spec=$(printf '%s\n' "${THEMES[@]}")
    ctest --test-dir "$build_dir" --show-only=json-v1 \
      | THEMES_SPEC="$themes_spec" NOT_IN_CI="$NOT_IN_CI_LABELS" python3 -c '
import json, os, re, sys

themes = []
for line in os.environ["THEMES_SPEC"].splitlines():
    name, include, exclude = line.split()
    themes.append((name, re.compile(include), None if exclude == "-" else re.compile(exclude)))
not_in_ci = re.compile("^(" + os.environ["NOT_IN_CI"] + ")$")

errors, skipped, count = [], [], 0
for test in json.load(sys.stdin)["tests"]:
    name = test["name"]
    labels = next((p["value"] for p in test.get("properties", []) if p["name"] == "LABELS"), [])
    if any(not_in_ci.match(label) for label in labels):
        skipped.append(name)
        continue
    count += 1
    owners = [t for t, inc, exc in themes if inc.search(name) and not (exc and exc.search(name))]
    if len(owners) != 1:
        errors.append(name + ": " + ("run by themes " + " and ".join(owners) if owners else "run by no theme"))

print(f"{count} tests, each run by exactly one theme" if not errors else f"{len(errors)} of {count} tests are not run by exactly one theme:")
for error in errors:
    print("  " + error)
print(len(skipped), "tests not run in CI (labels " + os.environ["NOT_IN_CI"] + ")")
sys.exit(1 if errors else 0)
'
    ;;

  "")
    echo "Usage: $0 <theme> <build-dir> | check <build-dir> | list" >&2
    exit 2
    ;;

  *)
    theme="$1"
    build_dir="${2:?build directory}"
    include=$(theme_field "$theme" 1)
    exclude=$(theme_field "$theme" 2)
    args=(--test-dir "$build_dir" -R "$include" -LE "$NOT_IN_CI_LABELS" --no-tests=error --output-on-failure)
    if [[ "$exclude" != "-" ]]; then args+=(-E "$exclude"); fi
    echo "ctest ${args[*]}"
    ctest "${args[@]}"
    ;;

esac
