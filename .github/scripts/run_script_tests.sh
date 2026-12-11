#!/usr/bin/env bash
set -euo pipefail
python3 .github/scripts/check_android_regex.py
python3 .github/scripts/check_vendor_content.py
node --test .github/scripts/issue-triage/test-titles.js
for test in .github/scripts/test_*.py .github/actions/triage/test_*.py; do
    python3 "$test"
done
for test in extensions/*/src/test/js/*.test.js; do
    # No extension JS tests exist in this repo (the only ones upstream
    # belong to apps that were removed); skip the literal unmatched glob.
    [ -e "$test" ] || continue
    node "$test"
done
