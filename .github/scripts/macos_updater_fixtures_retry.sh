#!/usr/bin/env bash
# Re-runs the updater fixture job of a MacOS updater fixtures. run when GitHub
# cancelled it before any runner was assigned. Called by
# macos_updater_fixtures_retry.yml, which runs from the default branch.
#
# Inputs (environment): GITHUB_REPOSITORY, RUN_ID, RUN_ATTEMPT, MAX_ATTEMPTS,
# RETRY_DELAY_SECONDS, EVENT_NAME, EVENT_HEAD_SHA, PR_NUMBER. Optional:
# GITHUB_STEP_SUMMARY. The gh CLI comes from PATH and needs actions:write.
set -euo pipefail

require_number() {
  if [[ ! "$1" =~ ^[0-9]+$ ]]; then
    echo "::error::Refusing to retry with a malformed run ID, attempt or delay."
    exit 1
  fi
}
require_number "$RUN_ID"
require_number "$RUN_ATTEMPT"
require_number "$MAX_ATTEMPTS"
require_number "$RETRY_DELAY_SECONDS"
if [[ ! "$EVENT_HEAD_SHA" =~ ^[0-9a-f]{40}$ ]]; then
  echo "::error::Refusing to retry with a malformed head SHA."
  exit 1
fi
if [[ "$EVENT_NAME" != pull_request ]]; then
  echo "::notice::Not a pull request run; nothing to retry."
  exit 0
fi
if [[ ! "$PR_NUMBER" =~ ^[0-9]+$ ]]; then
  echo "::error::Refusing to retry a pull request run without a PR number."
  exit 1
fi

# Prints "<job id><TAB><check run id>" for the cancelled fixture job of the
# triggering attempt that never had steps, or nothing when there is none. The
# attempt's own job list is used, so a delayed event never reads a newer attempt.
# A failed API call fails the script.
find_job() {
  gh api --paginate "repos/$GITHUB_REPOSITORY/actions/runs/$RUN_ID/attempts/$RUN_ATTEMPT/jobs?per_page=100" \
    --jq '.jobs[]' | jq -s -r '
      [.[] | select(.name | startswith("test: updater-fixtures ("))
        | select(.conclusion == "cancelled") | select((.steps | length) == 0)]
      | .[0] // empty | [.id, (.check_run_url | split("/") | last)] | @tsv'
}

current_head() {
  gh api "repos/$GITHUB_REPOSITORY/pulls/$PR_NUMBER" --jq '.head.sha'
}

# The run's latest attempt. A newer attempt makes this event stale.
latest_attempt() {
  gh api "repos/$GITHUB_REPOSITORY/actions/runs/$RUN_ID" --jq '.run_attempt'
}

found="$(find_job)"
if [[ -z "$found" ]]; then
  echo "::notice::No updater fixture job was cancelled before a runner was assigned."
  exit 0
fi
IFS=$'\t' read -r job_id check_run_id <<< "$found"

# GitHub's own annotation. A user cancel or a concurrency cancel never has it.
# The lookup runs outside any condition so that its failure stops the script.
notes="$(gh api "repos/$GITHUB_REPOSITORY/check-runs/$check_run_id/annotations" \
  --jq '[.[].message] | join("\n")')"
if ! grep -q 'not acquired by Runner of type hosted' <<< "$notes"; then
  echo "::notice::Job $job_id was not cancelled for lack of a runner; not retrying."
  exit 0
fi

# A delayed event for an attempt that has since been superseded must neither queue
# another attempt nor report exhaustion for the newer run.
attempt_now="$(latest_attempt)"
if [[ "$attempt_now" != "$RUN_ATTEMPT" ]]; then
  echo "::notice::Attempt $RUN_ATTEMPT is no longer the latest of run $RUN_ID; not retrying."
  exit 0
fi

# A pull request whose head has moved has a newer run; leave this one alone. This
# check comes before the budget, so a superseded run never reports exhaustion.
head_sha="$(current_head)"
if [[ "$head_sha" != "$EVENT_HEAD_SHA" ]]; then
  echo "::notice::The pull request moved to a newer head; not retrying run $RUN_ID."
  exit 0
fi

if (( RUN_ATTEMPT >= MAX_ATTEMPTS )); then
  message="Run $RUN_ID attempt $RUN_ATTEMPT: the updater fixture job never got a runner after $MAX_ATTEMPTS attempts; the run stays red."
  echo "::error::$message"
  if [[ -n "${GITHUB_STEP_SUMMARY:-}" ]]; then
    { echo "### Updater fixture runner retry"; echo; echo "$message"; } >> "$GITHUB_STEP_SUMMARY"
  fi
  exit 1
fi

echo "Waiting $RETRY_DELAY_SECONDS seconds before retrying job $job_id of run $RUN_ID."
sleep "$RETRY_DELAY_SECONDS"

# Decide again after the wait: the head may have moved, or the job may have changed.
head_sha="$(current_head)"
if [[ "$head_sha" != "$EVENT_HEAD_SHA" ]]; then
  echo "::notice::The pull request moved to a newer head; not retrying run $RUN_ID."
  exit 0
fi
found="$(find_job)"
if [[ "$found" != "$job_id"$'\t'"$check_run_id" ]]; then
  echo "::notice::Run $RUN_ID no longer needs a retry after the wait."
  exit 0
fi

# Check again immediately before queueing: a newer attempt may have started.
attempt_now="$(latest_attempt)"
if [[ "$attempt_now" != "$RUN_ATTEMPT" ]]; then
  echo "::notice::Attempt $RUN_ATTEMPT is no longer the latest of run $RUN_ID; not retrying."
  exit 0
fi

gh run rerun "$RUN_ID" --repo "$GITHUB_REPOSITORY" --job "$job_id"
echo "Re-ran job $job_id of run $RUN_ID (attempt $RUN_ATTEMPT)."
