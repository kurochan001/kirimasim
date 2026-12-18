#!/bin/sh
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

# Downloads the newest map from each mistake to the test that caught it
# (tools/mutants.py --memory), which the mutants-memory job of nightly.yml
# keeps as the artifact mutants-memory, into <dir>/mutants-memory.json.
#
#   tools/fetch_mutants_memory.sh <dir>
#
# Needs gh with GH_TOKEN (contents: read, actions: read) and
# GITHUB_REPOSITORY. Only an artifact of a run of this repository's main
# branch counts: a fork's run can leave one of the same name here. The map
# only changes which test runs first, so the night goes on without it: when
# there is none, or it cannot be read, this says so and exits with 0.

set -u
dir=${1:?usage: tools/fetch_mutants_memory.sh <dir>}

run=$(gh api "repos/$GITHUB_REPOSITORY/actions/artifacts?name=mutants-memory&per_page=100" \
    --jq '[.artifacts[] | select((.expired | not)
            and .workflow_run.head_branch == "main"
            and .workflow_run.head_repository_id == .workflow_run.repository_id)]
          | max_by(.created_at) | .workflow_run.id // empty') || run=
if [ -z "$run" ]; then
    echo "mutants-memory: no earlier map; every mistake runs the whole suite"
    exit 0
fi
mkdir -p "$dir"
if gh run download "$run" --repo "$GITHUB_REPOSITORY" --name mutants-memory --dir "$dir"; then
    echo "mutants-memory: the map of run $run"
else
    rm -f "$dir/mutants-memory.json"
    echo "mutants-memory: the map of run $run cannot be read; going on without it"
fi
