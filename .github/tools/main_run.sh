#!/usr/bin/env bash
# main_run.sh -- print main's last successful ci.yml run: the tests and the test build a push to main
# writes for later runs. Prints nothing when there is none. Reads GITHUB_REPOSITORY and GH_TOKEN.
# The records of tests are another run's: a push to main tests nothing (tested_run.sh).
set -uo pipefail
gh run list -R "${GITHUB_REPOSITORY:?main_run.sh: GITHUB_REPOSITORY is not set}" --workflow ci.yml \
   --branch main --status success --limit 1 --json databaseId -q '.[0].databaseId // empty' 2>/dev/null || true
