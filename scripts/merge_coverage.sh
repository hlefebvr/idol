#!/usr/bin/env bash

set -euo pipefail

report_files=()
while IFS= read -r -d '' file; do
    report_files+=("$file")
done < <(find . -type f -name 'coverage__*.info' -print0)

if ((${#report_files[@]} == 0)); then
    echo "No coverage reports found to merge." >&2
    exit 1
fi

lcov_args=()
for file in "${report_files[@]}"; do
    lcov_args+=(--add-tracefile "$file")
done

# Preserve line coverage when a report has inconsistent function counters.
lcov --ignore-errors inconsistent "${lcov_args[@]}" --output-file coverage.info
