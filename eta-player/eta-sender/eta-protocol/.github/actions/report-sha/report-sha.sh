#!/usr/bin/env bash
# Prints the commit a commit status belongs on (see action.yml). Reads EVENT, PR_HEAD and GITHUB_SHA; run it in the
# checkout. Tested by tests/report_sha_test.sh.
set -eu
head=$(git rev-parse HEAD)
if [ "${EVENT:-}" = pull_request ] && [ "$head" = "${GITHUB_SHA:-}" ]; then
  [ -n "${PR_HEAD:-}" ] || { echo "report-sha: pull_request run without pull_request.head.sha" >&2; exit 1; }
  echo "$PR_HEAD"   # HEAD is GitHub's merge of the pull request
else
  echo "$head"
fi
