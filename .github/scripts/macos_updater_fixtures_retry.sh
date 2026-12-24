#!/usr/bin/env bash
# Re-runs the updater fixture job of a MacOS updater fixtures. run when GitHub
# cancelled it before any runner was assigned, unless a newer run at the same
# head holds the job or the pull request moved on. Called by
# macos_updater_fixtures_retry.yml, which runs from the default branch.
#
# Inputs (environment): GITHUB_REPOSITORY, RUN_ID, RUN_ATTEMPT, MAX_ATTEMPTS,
# RETRY_DELAY_SECONDS, EVENT_NAME, EVENT_HEAD_SHA, EVENT_HEAD_BRANCH,
# PR_NUMBER. Optional: GITHUB_STEP_SUMMARY, RUN_LOOKUP_POLL_SECONDS. The gh CLI comes from PATH and
# needs actions:write.
set -euo pipefail
poll_seconds="${RUN_LOOKUP_POLL_SECONDS:-15}"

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
if [[ -z "$EVENT_HEAD_BRANCH" ]]; then
  echo "::error::Refusing to retry a pull request run without a head branch."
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

# Stops when the pull request has a newer head, or a merge conflict: the conflict
# sweep withdraws macos-build then, and cannot cancel a run that already
# completed. An unknown mergeability (null) does not stop the retry.
stop_if_pr_moved_on() {
  local pr head_sha mergeable
  pr="$(gh api "repos/$GITHUB_REPOSITORY/pulls/$PR_NUMBER" \
    --jq '[.head.sha, (.mergeable | tostring)] | @tsv')"
  IFS=$'\t' read -r head_sha mergeable <<< "$pr"
  if [[ "$head_sha" != "$EVENT_HEAD_SHA" ]]; then
    echo "::notice::The pull request moved to a newer head; not retrying run $RUN_ID."
    exit 0
  fi
  if [[ "$mergeable" == false ]]; then
    echo "::notice::The pull request has a merge conflict; not retrying run $RUN_ID."
    exit 0
  fi
}

# Stops when a newer run of this pull request at this head holds the fixture job:
# re-running this one would cancel or replace it. Its runs are those of its head
# branch; another pull request at the same commit has its own concurrency group.
# A run started by another label skips the job under a different name and does
# not count. An unfinished run without jobs yet is undecided. The list is read
# again until it holds no run left to look up, since the label can be added while
# jobs are read. A push or a newer attempt can land meanwhile too, so both are
# checked before each repeat. This only ever stops the retry; it never picks a
# run to re-run.
stop_if_newer_fixture_run() {
  local scan newer newer_id status state looked_up cleared=" " undecided=""
  for scan in $(seq 20); do
    if ((scan > 1)); then
      if [[ -n "$undecided" ]]; then
        sleep "$poll_seconds"
      fi
      stop_if_pr_moved_on
      stop_if_attempt_superseded
    fi
    newer="$(gh api --paginate "repos/$GITHUB_REPOSITORY/actions/workflows/macos_updater_fixtures.yml/runs?event=pull_request&head_sha=$EVENT_HEAD_SHA&per_page=100" \
      --jq '.workflow_runs[]' | jq -r --argjson id "$RUN_ID" \
        --arg branch "$EVENT_HEAD_BRANCH" --arg repo "$GITHUB_REPOSITORY" \
        'select(.id > $id and .head_branch == $branch and .head_repository.full_name == $repo)
          | "\(.id) \(.status)"')"
    looked_up=""
    undecided=""
    while read -r newer_id status; do
      [[ -n "$newer_id" && "$cleared" != *" $newer_id "* ]] || continue
      require_number "$newer_id"
      state="$(gh api --paginate "repos/$GITHUB_REPOSITORY/actions/runs/$newer_id/jobs?per_page=100" \
        --jq '.jobs[]' | jq -s -r '
          if any(.[]; .name | startswith("test: updater-fixtures (")) then "fixture"
          elif length == 0 then "none"
          else "other" end')"
      if [[ "$state" == fixture ]]; then
        echo "::notice::Run $newer_id is a newer fixture run at this head; not retrying run $RUN_ID."
        exit 0
      fi
      if [[ "$state" == none && "$status" != completed ]]; then
        undecided="$newer_id"
      else
        cleared+="$newer_id "
        looked_up="$newer_id"
      fi
    done <<< "$newer"
    # Nothing was looked up after this list was read, so it is still current.
    [[ -n "$looked_up$undecided" ]] || return 0
  done
  echo "::error::The newer runs at this head are still unsettled; cannot tell whether one replaces run $RUN_ID."
  exit 1
}

# Stops when the run has a newer attempt: that makes this event stale.
stop_if_attempt_superseded() {
  local attempt_now
  attempt_now="$(gh api "repos/$GITHUB_REPOSITORY/actions/runs/$RUN_ID" --jq '.run_attempt')"
  if [[ "$attempt_now" != "$RUN_ATTEMPT" ]]; then
    echo "::notice::Attempt $RUN_ATTEMPT is no longer the latest of run $RUN_ID; not retrying."
    exit 0
  fi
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
stop_if_attempt_superseded

# A superseded or withdrawn run is left alone. These checks come before the
# budget, so such a run never reports exhaustion.
stop_if_pr_moved_on
stop_if_newer_fixture_run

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

# Decide again after the wait: the pull request or the job may have changed.
stop_if_pr_moved_on
found="$(find_job)"
if [[ "$found" != "$job_id"$'\t'"$check_run_id" ]]; then
  echo "::notice::Run $RUN_ID no longer needs a retry after the wait."
  exit 0
fi

# Check again immediately before queueing: a newer attempt may have started.
stop_if_attempt_superseded
# Last, because the label may have been added again during the wait.
stop_if_newer_fixture_run

gh run rerun "$RUN_ID" --repo "$GITHUB_REPOSITORY" --job "$job_id"
echo "Re-ran job $job_id of run $RUN_ID (attempt $RUN_ATTEMPT)."
