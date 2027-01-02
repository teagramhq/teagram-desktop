#!/usr/bin/env bash
# Re-runs a macOS job of a MacOS. run that GitHub cancelled before a runner was
# assigned: the build itself or the dependency artifact build it waits for.
# mac_runner_retry.yml calls this with the run's values in the
# environment; macos_runner_retry.py decides which jobs qualify.
# The jq programs quote their variables with $, so SC2016 does not apply here.
# shellcheck disable=SC2016
set -euo pipefail

script_dir="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)"
work="$(mktemp -d)"
trap 'rm -rf -- "$work"' EXIT

jobs_file="$work/jobs.json"
rows_file="$work/rows.tsv"
annotations_file="$work/annotations.json"
rerun_file="$work/rerun.txt"
newer_file="$work/newer-run.txt"

fail() {
  echo "::error::$*" >&2
  exit 1
}

for value in "$RUN_ID" "$RUN_ATTEMPT" "$MAX_ATTEMPTS" "$RETRY_DELAY_SECONDS"; do
  [[ "$value" =~ ^[0-9]+$ ]] || fail "Refusing to retry with a malformed run ID, attempt or delay."
done
[[ "$EVENT_HEAD_SHA" =~ ^[0-9a-f]{40}$ ]] || fail "Refusing to retry with a malformed head SHA."
[[ -n "$HEAD_BRANCH" ]] || fail "Refusing to retry without the run's head branch."

# A dispatch can join a pull request's concurrency group through pull_request_branch.
# The API does not report that group or the pull request's state, so a dispatch
# retry could cancel a current PR run. Dispatched runs are never retried.
if [[ "$EVENT_NAME" == workflow_dispatch ]]; then
  echo "::notice::Run $RUN_ID is a manual dispatch, which can share a pull request's concurrency group without showing it; not retrying it."
  exit 0
fi

# Reads the run's current jobs, then the annotations of each cancelled macOS job.
collect() {
  local job_id check_run_id notes annotations
  gh api --paginate "repos/$GITHUB_REPOSITORY/actions/runs/$RUN_ID/jobs?filter=latest&per_page=100" \
    --jq '.jobs[]' | jq -s '.' > "$jobs_file" || fail "Could not read the jobs of run $RUN_ID."
  jq -r '.[] | select((.name | startswith("MacOS (")) or .name == "build: macos-deps-artifact")
    | select(.conclusion == "cancelled")
    | [.id, (.check_run_url | split("/") | last)] | @tsv' "$jobs_file" > "$rows_file" \
    || fail "Could not read the job list of run $RUN_ID."
  annotations='{}'
  while IFS=$'\t' read -r job_id check_run_id; do
    [[ -n "$job_id" ]] || continue
    notes="$(gh api --paginate "repos/$GITHUB_REPOSITORY/check-runs/$check_run_id/annotations" \
      --jq '.[]' | jq -s '.')" || fail "Could not read the annotations of job $job_id."
    annotations="$(jq --arg id "$job_id" --argjson notes "$notes" '. + {($id): $notes}' \
      <<<"$annotations")" || fail "Could not record the annotations of job $job_id."
  done < "$rows_file"
  printf '%s\n' "$annotations" > "$annotations_file"
}

# Stops when the run has moved past the attempt this worker was started for. The
# newer attempt has its own completion event and decides for itself, so a stale
# attempt count can never schedule a rerun.
ensure_latest_attempt() {
  local attempt
  attempt="$(gh api "repos/$GITHUB_REPOSITORY/actions/runs/$RUN_ID" --jq '.run_attempt')" \
    || fail "Could not read the current attempt of run $RUN_ID."
  [[ "$attempt" =~ ^[0-9]+$ ]] || fail "Unexpected attempt number for run $RUN_ID: $attempt."
  if [[ "$attempt" != "$RUN_ATTEMPT" ]]; then
    echo "::notice::Run $RUN_ID is at attempt $attempt, not $RUN_ATTEMPT; the newer attempt decides for itself."
    exit 0
  fi
}

# True when a later MacOS. run requests the build in this run's concurrency group, which
# mac.yml keys as seed/<branch> for push and schedule, pr/<head repo>/<head branch> for
# pull requests, and ref/... or pr/... for dispatches. Push and schedule runs of a branch
# share seed/<branch> and never a dispatch. A pull request run shares its head
# repo and branch with other pull request runs. A dispatch can join a PR group through
# pull_request_branch, which is not in the API, so every dispatch counts for pull request
# runs. Dispatched runs are never retried (see above). A run started by an unrelated label
# skips the build jobs and does not count. GitHub lists a skipped matrix job under its
# unexpanded name, MacOS. A run that does not list the MacOS job yet is still undecided.
newer_run() {
  local runs_json candidates candidate states
  runs_json="$(gh api -X GET "repos/$GITHUB_REPOSITORY/actions/workflows/mac.yml/runs" -f per_page=100 \
    --jq '.workflow_runs[] | {id, event, repo: .head_repository.full_name, branch: .head_branch}' \
    | jq -s '.')" || fail "Could not list the MacOS. runs of $GITHUB_REPOSITORY."
  # The list is newest first. A full page whose last run is still newer than this one
  # may hide runs that matter, so stop rather than guess.
  if jq -e --argjson run "$RUN_ID" 'length >= 100 and (.[-1].id > $run)' <<<"$runs_json" > /dev/null; then
    fail "Too many MacOS. runs are newer than run $RUN_ID to check safely."
  fi
  candidates="$(jq -r --argjson run "$RUN_ID" --arg event "$EVENT_NAME" --arg branch "$HEAD_BRANCH" --arg repo "$GITHUB_REPOSITORY" '
    # GitHub matches concurrency group keys case-insensitively, so names compare lowercased.
    def low: (. // "") | ascii_downcase;
    # A run that cannot be attributed to a repository and branch counts as superseding (fail closed).
    .[] | select(.id > $run and (
      ((($event == "push") or ($event == "schedule")) and ((.event == "push") or (.event == "schedule"))
        and ((.branch | low) == ($branch | low) or .branch == null or .branch == ""))
      or ($event == "pull_request" and .event == "pull_request"
        and ((((.repo | low) == ($repo | low)) and ((.branch | low) == ($branch | low))) or .repo == null or .repo == "" or .branch == null or .branch == ""))
      or ($event == "pull_request" and .event == "workflow_dispatch")
    ))
    | .id' <<<"$runs_json")" \
    || fail "Could not select the newer runs of run $RUN_ID."
  while read -r candidate; do
    [[ -n "$candidate" ]] || continue
    states="$(gh api --paginate "repos/$GITHUB_REPOSITORY/actions/runs/$candidate/jobs?per_page=100" \
      --jq '.jobs[] | select(.name == "MacOS" or (.name | startswith("MacOS (")) or .name == "build: macos-deps-artifact")
        | {name, conclusion: (.conclusion // "pending")} | tojson' | jq -s '.')" \
      || fail "Could not read the jobs of newer run $candidate."
    # A newer run whose MacOS job is not listed yet (queued, or still building dependencies) may
    # still request it, so it blocks the retry.
    if jq -e 'all(.[]; .name == "build: macos-deps-artifact") or any(.[]; .conclusion != "skipped")' <<<"$states" > /dev/null; then
      printf '%s\n' "$candidate" > "$newer_file"
      echo true
      return 0
    fi
  done <<<"$candidates"
  rm -f -- "$newer_file"
  echo false
}

# Decides from the live PR and the runs of its branch. A pull request run is only
# re-run while the PR is open, still targets dev, still carries macos-build, has the
# same head and has no newer run.
decide() {
  local head="" state="" base="" labeled="" row pr_current=true newer=false decision
  if [[ "$EVENT_NAME" == pull_request ]]; then
    [[ "$PR_NUMBER" =~ ^[0-9]+$ ]] || fail "Refusing to retry a pull request run without a PR number."
    row="$(gh api "repos/$GITHUB_REPOSITORY/pulls/$PR_NUMBER" \
      --jq '[.head.sha, .state, .base.ref, ([.labels[].name] | index("macos-build") != null | tostring)] | @tsv')" \
      || fail "Could not read PR $PR_NUMBER; not retrying."
    IFS=$'\t' read -r head state base labeled <<<"$row" \
      || fail "Could not parse PR $PR_NUMBER; not retrying."
    if [[ "$state" != open || "$base" != dev || "$labeled" != true ]]; then
      pr_current=false
    fi
  fi
  newer="$(newer_run)" || fail "Could not check for newer runs of run $RUN_ID."
  decision="$(python3 "$script_dir/macos_runner_retry.py" decide \
    --jobs "$jobs_file" \
    --annotations "$annotations_file" \
    --run-attempt "$RUN_ATTEMPT" \
    --max-attempts "$MAX_ATTEMPTS" \
    --event-head-sha "$EVENT_HEAD_SHA" \
    --current-head-sha "$head" \
    --pr-current "$pr_current" \
    --newer-run "$newer")" || fail "Could not decide whether run $RUN_ID needs a retry."
  printf '%s\n' "$decision"
}

ensure_latest_attempt
collect
first="$(decide)"
echo "First decision: $first"
first_kind="$(jq -r .decision <<<"$first")" || fail "Could not read the first decision for run $RUN_ID."
case "$first_kind" in
  none)
    unmatched="$(jq -r '[.unmatched[] | "\(.job_name) (job \(.job_id)): " + (if (.annotations | length) == 0 then "no annotations" else (.annotations | join(" | ")) end)] | join("; ")' <<<"$first")" \
      || fail "Could not read the unmatched jobs of run $RUN_ID."
    if [[ -z "$unmatched" ]]; then
      echo "No macOS job was cancelled before getting a runner."
    else
      echo "::notice::No macOS job was cancelled before getting a runner with a capacity annotation, so none is retried. Cancelled before a runner without one: $unmatched."
    fi
    exit 0
    ;;
  superseded)
    if [[ "$EVENT_NAME" == pull_request ]]; then
      echo "::notice::The pull request is no longer current (head moved, closed, retargeted, unlabelled or superseded); not retrying run $RUN_ID."
    else
      newer_id="$(cat "$newer_file")" || fail "Could not read the newer run that supersedes run $RUN_ID."
      echo "::notice::Run $RUN_ID is superseded by newer run $newer_id on $HEAD_BRANCH; not retrying."
    fi
    exit 0
    ;;
  exhausted)
    message="$(jq -r --arg run "$RUN_ID" '"Run \($run) attempt \(.run_attempt): \(.job_names | join(", ")) never got a runner after \(.max_attempts) attempts; the run stays red."' <<<"$first")" \
      || fail "Could not build the exhaustion message for run $RUN_ID."
    echo "::error::$message" >&2
    { echo "### MacOS runner retry"; echo; echo "$message"; } >> "$GITHUB_STEP_SUMMARY"
    exit 1
    ;;
  retry) ;;
  *) fail "Unexpected first decision for run $RUN_ID: $first_kind." ;;
esac

echo "Waiting $RETRY_DELAY_SECONDS seconds before retrying run $RUN_ID."
sleep "$RETRY_DELAY_SECONDS"

# Decide again after the wait: the attempt, the head or the job may have changed.
ensure_latest_attempt
collect
second="$(decide)"
echo "Second decision: $second"
second_kind="$(jq -r .decision <<<"$second")" || fail "Could not read the second decision for run $RUN_ID."
if [[ "$second_kind" != retry ]]; then
  echo "::notice::Run $RUN_ID no longer needs a retry after the wait."
  exit 0
fi

jq -r '.job_ids[]' <<<"$second" > "$rerun_file" \
  || fail "Could not read the jobs to re-run for run $RUN_ID."
while read -r job_id; do
  echo "Re-running job $job_id of run $RUN_ID (attempt $RUN_ATTEMPT of $MAX_ATTEMPTS)."
  gh run rerun "$RUN_ID" --repo "$GITHUB_REPOSITORY" --job "$job_id" \
    || fail "Could not re-run job $job_id of run $RUN_ID."
done < "$rerun_file"
{ echo "### MacOS runner retry"; echo; echo "Re-ran the macOS job(s) cancelled before a runner was assigned in run $RUN_ID (attempt $RUN_ATTEMPT of $MAX_ATTEMPTS)."; } >> "$GITHUB_STEP_SUMMARY"
