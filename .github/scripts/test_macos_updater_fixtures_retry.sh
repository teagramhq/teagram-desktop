#!/usr/bin/env bash
# Runs macos_updater_fixtures_retry.sh against a fake gh and checks each decision.
set -euo pipefail

scripts_dir="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)"
script="$scripts_dir/macos_updater_fixtures_retry.sh"
# The attempt budget is the workflow's own value, so the cases below test the real limit.
max_attempts="$(sed -n 's/^ *MAX_ATTEMPTS: "\([0-9]*\)"$/\1/p' \
  "$scripts_dir/../workflows/macos_updater_fixtures_retry.yml")"
[[ "$max_attempts" =~ ^[0-9]+$ ]] || { echo "No MAX_ATTEMPTS in the retry workflow."; exit 1; }
temp_dir="$(mktemp -d)"
trap 'rm -rf "$temp_dir"' EXIT

fake_bin="$temp_dir/bin"
mkdir -p "$fake_bin"
# The fake serves files from $FAKE_DIR. It applies --jq with the real jq, and
# records every re-run request in rerun.log. Sequence variables list the value
# each successive lookup returns; the last one repeats. The run list and a newer
# run's jobs each have a first and a later answer.
cat > "$fake_bin/gh" <<'FAKE_GH'
#!/usr/bin/env bash
set -euo pipefail
if [[ "$1 $2" == "run rerun" ]]; then
  echo "$*" >> "$FAKE_DIR/rerun.log"
  exit 0
fi
[[ "$1" == api ]] || exit 2
shift
endpoint=""
jq_expr=""
while (($#)); do
  case "$1" in
    --paginate) shift ;;
    --jq) jq_expr="$2"; shift 2 ;;
    *) endpoint="$1"; shift ;;
  esac
done

# next_value COUNT_NAME SEQUENCE: prints the value for this call of the lookup.
next_value() {
  local count_file="$FAKE_DIR/$1.calls" calls index
  local -a values
  calls="$(cat "$count_file" 2>/dev/null || echo 0)"
  calls=$((calls + 1))
  echo "$calls" > "$count_file"
  read -r -a values <<< "$2"
  index=$((calls - 1))
  if ((index >= ${#values[@]})); then index=$((${#values[@]} - 1)); fi
  echo "${values[$index]}"
}

# first_or_later NAME: the file for the first call of the lookup, then the later one.
first_or_later() {
  echo "$FAKE_DIR/$1_$(next_value "$1" "1 2").json"
}

case "$endpoint" in
  */actions/workflows/macos_updater_fixtures.yml/runs\?*)
    [[ -z "${FAKE_RUNS_FAIL:-}" ]] || { echo "run list lookup failed" >&2; exit 1; }
    # Only the runs of this head are a valid question.
    [[ "$endpoint" == *head_sha=08d1f9a9b05a0eaacbce7e5225dd71d9bc387a0b* \
      && "$endpoint" == *event=pull_request* ]] || exit 5
    src="$(first_or_later runs)" ;;
  */attempts/*/jobs*)
    # Only the attempt's own job list exists, so a request for another attempt fails.
    [[ "$endpoint" =~ /attempts/([0-9]+)/jobs ]] || exit 4
    src="$FAKE_DIR/jobs_attempt_${BASH_REMATCH[1]}.json"
    [[ -f "$src" ]] || { echo "no job list for attempt ${BASH_REMATCH[1]}" >&2; exit 4; }
    [[ -z "${FAKE_JOBS_FAIL:-}" ]] || { echo "jobs lookup failed" >&2; exit 1; } ;;
  */actions/runs/48186613995/jobs*)
    [[ -z "${FAKE_JOBS_FAIL:-}" ]] || { echo "jobs lookup failed" >&2; exit 1; }
    src="$FAKE_DIR/jobs.json" ;;
  */actions/runs/*/jobs*)
    [[ -z "${FAKE_NEWER_JOBS_FAIL:-}" ]] || { echo "newer jobs lookup failed" >&2; exit 1; }
    src="$(first_or_later newer_jobs)"
    # The label is added again while this lookup is in flight: the run list changes.
    if [[ -f "$FAKE_DIR/runs_after_jobs.json" ]]; then
      cp "$FAKE_DIR/runs_after_jobs.json" "$FAKE_DIR/runs_1.json"
      cp "$FAKE_DIR/runs_after_jobs.json" "$FAKE_DIR/runs_2.json"
    fi
    # A push lands while this lookup is in flight.
    if [[ -f "$FAKE_DIR/pull_after_jobs.json" ]]; then
      cp "$FAKE_DIR/pull_after_jobs.json" "$FAKE_DIR/pull.json"
    fi ;;
  */annotations)
    [[ -z "${FAKE_ANNOTATIONS_FAIL:-}" ]] || { echo "annotations lookup failed" >&2; exit 1; }
    src="$FAKE_DIR/annotations.json" ;;
  */pulls/*)
    [[ -z "${FAKE_HEAD_FAIL:-}" ]] || { echo "pull lookup failed" >&2; exit 1; }
    if [[ -n "${FAKE_HEAD_SEQUENCE:-}${FAKE_MERGEABLE_SEQUENCE:-}" ]]; then
      sha="$(next_value head "${FAKE_HEAD_SEQUENCE:-08d1f9a9b05a0eaacbce7e5225dd71d9bc387a0b}")"
      mergeable="$(next_value mergeable "${FAKE_MERGEABLE_SEQUENCE:-null}")"
      printf '{"head":{"sha":"%s"},"mergeable":%s}\n' "$sha" "$mergeable" > "$FAKE_DIR/pull.json"
    fi
    src="$FAKE_DIR/pull.json" ;;
  */actions/runs/*)
    if [[ -n "${FAKE_RUN_ATTEMPT_SEQUENCE:-}" ]]; then
      attempt="$(next_value run_attempt "$FAKE_RUN_ATTEMPT_SEQUENCE")"
      printf '{"run_attempt":%s}\n' "$attempt" > "$FAKE_DIR/run.json"
    fi
    src="$FAKE_DIR/run.json" ;;
  *) echo "unexpected endpoint: $endpoint" >&2; exit 3 ;;
esac
if [[ -n "$jq_expr" ]]; then
  jq -r "$jq_expr" "$src"
else
  cat "$src"
fi
FAKE_GH
chmod +x "$fake_bin/gh"

head_sha=08d1f9a9b05a0eaacbce7e5225dd71d9bc387a0b
cancelled_job='{"id":147903216451,"name":"test: updater-fixtures (macos-arm64)","conclusion":"cancelled","steps":[],"check_run_url":"https://api.github.com/repos/teagramhq/teagram-desktop/check-runs/147903216451"}'
not_acquired='[{"message":"The job was not acquired by Runner of type hosted even after multiple attempts"}]'

# fixture_run ID STATUS [HEAD_BRANCH [HEAD_REPOSITORY]]
fixture_run() {
  printf '{"id":%s,"status":"%s","head_branch":"%s","head_repository":{"full_name":"%s"}}' \
    "$1" "$2" "${3:-topic}" "${4:-teagramhq/teagram-desktop}"
}
own_run="$(fixture_run 48186613995 completed)"
older_run="$(fixture_run 48186600000 in_progress)"
newer_run="$(fixture_run 48186700000 in_progress)"
newer_done_run="$(fixture_run 48186700000 completed)"
newest_run="$(fixture_run 48186800000 queued)"
other_pr_run="$(fixture_run 48186700000 in_progress other-topic)"
fork_run="$(fixture_run 48186700000 in_progress topic contributor/teagram-desktop)"
fixture_job='{"name":"test: updater-fixtures (macos-arm64)","status":"queued","conclusion":null}'
skipped_job='{"name":"ops: skip-updater-fixtures","status":"completed","conclusion":"skipped"}'

failures=0

# run_case NAME EXPECTED_EXIT EXPECTED_RERUNS [env assignments...]
# Environment read by the case: ATTEMPT (triggering attempt, default 1),
# LATEST_ATTEMPT (the run's latest attempt, default ATTEMPT), JOBS (the job list of
# the triggering attempt), LATEST_JOBS (the latest attempt's list, default JOBS),
# ANNOTATIONS, HEAD_NOW, EVENT. RUNS and LATER_RUNS are the fixture runs at the
# head at the first and at every later lookup (default: only the triggering run);
# NEWER_JOBS and LATER_NEWER_JOBS are a newer run's jobs, likewise. RUNS_AFTER_JOBS
# replaces the run list, and HEAD_AFTER_JOBS the PR head, once a newer run's jobs
# were looked up.
run_case() {
  local name="$1" expected_exit="$2" expected_reruns="$3"
  shift 3
  local attempt="${ATTEMPT:-1}"
  local latest="${LATEST_ATTEMPT:-$attempt}"
  local case_dir="$temp_dir/$name"
  mkdir -p "$case_dir"
  : > "$case_dir/rerun.log"
  printf '{"jobs":[%s]}\n' "${JOBS:-$cancelled_job}" > "$case_dir/jobs_attempt_$attempt.json"
  printf '{"jobs":[%s]}\n' "${LATEST_JOBS:-${JOBS:-$cancelled_job}}" > "$case_dir/jobs.json"
  printf '{"run_attempt":%s}\n' "$latest" > "$case_dir/run.json"
  printf '%s\n' "${ANNOTATIONS:-$not_acquired}" > "$case_dir/annotations.json"
  printf '{"head":{"sha":"%s"}}\n' "${HEAD_NOW:-$head_sha}" > "$case_dir/pull.json"
  local runs="${RUNS:-$own_run}"
  printf '{"workflow_runs":[%s]}\n' "$runs" > "$case_dir/runs_1.json"
  printf '{"workflow_runs":[%s]}\n' "${LATER_RUNS:-$runs}" > "$case_dir/runs_2.json"
  printf '{"jobs":[%s]}\n' "${NEWER_JOBS-}" > "$case_dir/newer_jobs_1.json"
  printf '{"jobs":[%s]}\n' "${LATER_NEWER_JOBS-${NEWER_JOBS-}}" > "$case_dir/newer_jobs_2.json"
  if [[ -n "${RUNS_AFTER_JOBS:-}" ]]; then
    printf '{"workflow_runs":[%s]}\n' "$RUNS_AFTER_JOBS" > "$case_dir/runs_after_jobs.json"
  fi
  if [[ -n "${HEAD_AFTER_JOBS:-}" ]]; then
    printf '{"head":{"sha":"%s"}}\n' "$HEAD_AFTER_JOBS" > "$case_dir/pull_after_jobs.json"
  fi

  local exit_code=0
  env -i PATH="$fake_bin:/usr/bin:/bin" FAKE_DIR="$case_dir" \
    FAKE_JOBS_FAIL="${FAKE_JOBS_FAIL:-}" FAKE_ANNOTATIONS_FAIL="${FAKE_ANNOTATIONS_FAIL:-}" \
    FAKE_HEAD_FAIL="${FAKE_HEAD_FAIL:-}" FAKE_HEAD_SEQUENCE="${FAKE_HEAD_SEQUENCE:-}" \
    FAKE_RUN_ATTEMPT_SEQUENCE="${FAKE_RUN_ATTEMPT_SEQUENCE:-}" \
    FAKE_RUNS_FAIL="${FAKE_RUNS_FAIL:-}" FAKE_NEWER_JOBS_FAIL="${FAKE_NEWER_JOBS_FAIL:-}" \
    FAKE_MERGEABLE_SEQUENCE="${FAKE_MERGEABLE_SEQUENCE:-}" RUN_LOOKUP_POLL_SECONDS=0 \
    GITHUB_REPOSITORY=teagramhq/teagram-desktop \
    RUN_ID=48186613995 RUN_ATTEMPT="$attempt" MAX_ATTEMPTS="$max_attempts" RETRY_DELAY_SECONDS=0 \
    EVENT_NAME="${EVENT:-pull_request}" EVENT_HEAD_SHA="$head_sha" PR_NUMBER=314 \
    EVENT_HEAD_BRANCH=topic \
    GITHUB_STEP_SUMMARY="$case_dir/summary.md" \
    "$@" bash "$script" > "$case_dir/out.txt" 2>&1 || exit_code=$?

  local reruns
  reruns="$(wc -l < "$case_dir/rerun.log" | tr -d ' ')"
  if [[ "$exit_code" != "$expected_exit" || "$reruns" != "$expected_reruns" ]]; then
    echo "FAIL $name: exit $exit_code (want $expected_exit), re-runs $reruns (want $expected_reruns)"
    sed 's/^/    /' "$case_dir/out.txt"
    failures=$((failures + 1))
  else
    echo "ok   $name"
  fi
}

cancelled_with_steps='{"id":1,"name":"test: updater-fixtures (macos-arm64)","conclusion":"cancelled","steps":[{"name":"Set up build tools and Xcode."}],"check_run_url":"https://x/check-runs/1"}'

run_case capacity_cancel_first_attempt 0 1
ATTEMPT=2 run_case capacity_cancel_second_attempt 0 1
# The old budget of three attempts stopped here; the new one retries past it.
ATTEMPT=3 run_case retries_past_old_limit 0 1
ATTEMPT=$((max_attempts - 1)) run_case last_retry_before_limit 0 1
ATTEMPT="$max_attempts" run_case attempt_limit_reached 1 0
if ! grep -q 'never got a runner' "$temp_dir/attempt_limit_reached/summary.md" 2>/dev/null; then
  echo "FAIL attempt_limit_reached: the step summary does not say the job never got a runner"
  failures=$((failures + 1))
fi
ANNOTATIONS='[]' run_case user_cancel_without_annotation 0 0
ANNOTATIONS='[{"message":"Some other failure"}]' run_case other_annotation 0 0
JOBS="$cancelled_with_steps" run_case cancelled_job_with_steps 0 0
JOBS='{"id":2,"name":"MacOS (non-store)","conclusion":"cancelled","steps":[],"check_run_url":"https://x/check-runs/2"}' \
  run_case no_fixture_job 0 0
# A delayed event for attempt 1 while attempt 3 is the latest. The latest attempt's
# list holds a cancelled fixture job too, so only the attempt check stops the re-run.
ATTEMPT=1 LATEST_ATTEMPT=3 run_case stale_event_superseded_attempt 0 0
ATTEMPT="$max_attempts" LATEST_ATTEMPT=$((max_attempts + 1)) run_case superseded_attempt_at_limit_stays_quiet 0 0
ATTEMPT=1 FAKE_RUN_ATTEMPT_SEQUENCE="1 2" run_case attempt_superseded_during_wait 0 0
# A superseded run at the limit is left alone, without an exhaustion error.
ATTEMPT="$max_attempts" HEAD_NOW=6a99bfb2adc47acd90dea89c0e0ad41bb7ed8268 run_case head_moved_at_limit 0 0
HEAD_NOW=6a99bfb2adc47acd90dea89c0e0ad41bb7ed8268 run_case head_moved 0 0
FAKE_HEAD_SEQUENCE="$head_sha 6a99bfb2adc47acd90dea89c0e0ad41bb7ed8268" run_case head_moved_after_wait 0 0
FAKE_HEAD_SEQUENCE="$head_sha $head_sha" run_case head_stable_after_wait 0 1
EVENT=push run_case not_a_pull_request 0 0
FAKE_ANNOTATIONS_FAIL=1 run_case annotations_lookup_fails 1 0
FAKE_HEAD_FAIL=1 run_case head_lookup_fails 1 0
FAKE_JOBS_FAIL=1 run_case jobs_lookup_fails 1 0

# The label was added again at this head: only the newest fixture run is retried.
RUNS="$newer_run,$own_run" NEWER_JOBS="$fixture_job" run_case newer_labelled_run 0 0
RUNS="$newer_done_run,$own_run" NEWER_JOBS="$fixture_job" run_case newer_finished_labelled_run 0 0
ATTEMPT="$max_attempts" RUNS="$newer_run,$own_run" NEWER_JOBS="$fixture_job" \
  run_case newer_run_at_limit_stays_quiet 0 0
RUNS="$own_run" LATER_RUNS="$newer_run,$own_run" NEWER_JOBS="$fixture_job" \
  run_case labelled_run_appears_during_wait 0 0
RUNS="$newer_done_run,$own_run" NEWER_JOBS="$skipped_job" run_case newer_skipped_run 0 1
RUNS="$older_run,$own_run" NEWER_JOBS="$fixture_job" run_case older_run_does_not_count 0 1
RUNS="$newer_done_run,$own_run" run_case newer_finished_run_without_jobs 0 1
RUNS="$newer_run,$own_run" LATER_NEWER_JOBS="$skipped_job" run_case undecided_run_turns_out_skipped 0 1
RUNS="$newer_run,$own_run" LATER_NEWER_JOBS="$fixture_job" run_case undecided_run_turns_out_labelled 0 0
RUNS="$newer_run,$own_run" run_case newer_run_stays_without_jobs 1 0
# The head moves while the last lookup before the re-run is polling.
RUNS="$own_run" LATER_RUNS="$newer_run,$own_run" LATER_NEWER_JOBS="$skipped_job" \
  FAKE_HEAD_SEQUENCE="$head_sha $head_sha 6a99bfb2adc47acd90dea89c0e0ad41bb7ed8268" \
  run_case head_moved_while_run_undecided 0 0
FAKE_RUNS_FAIL=1 run_case run_list_lookup_fails 1 0
RUNS="$newer_run,$own_run" FAKE_NEWER_JOBS_FAIL=1 run_case newer_jobs_lookup_fails 1 0

# The label is added again while the last lookup reads a skipped run's jobs.
RUNS="$own_run" LATER_RUNS="$newer_done_run,$own_run" NEWER_JOBS="$skipped_job" \
  LATER_NEWER_JOBS="$fixture_job" RUNS_AFTER_JOBS="$newest_run,$newer_done_run,$own_run" \
  run_case relabelled_during_last_job_lookup 0 0
# A push lands while the last lookup reads a skipped run's jobs.
RUNS="$own_run" LATER_RUNS="$newer_done_run,$own_run" NEWER_JOBS="$skipped_job" \
  HEAD_AFTER_JOBS=6a99bfb2adc47acd90dea89c0e0ad41bb7ed8268 \
  run_case head_moved_during_skipped_job_lookup 0 0
# A newer attempt starts while the last lookup is polling.
RUNS="$own_run" LATER_RUNS="$newer_run,$own_run" LATER_NEWER_JOBS="$skipped_job" \
  FAKE_RUN_ATTEMPT_SEQUENCE="1 1 2" run_case attempt_superseded_while_run_undecided 0 0
# Another pull request's run at the same head has its own concurrency group.
RUNS="$other_pr_run,$own_run" NEWER_JOBS="$fixture_job" run_case other_pull_request_same_head 0 1
RUNS="$fork_run,$own_run" NEWER_JOBS="$fixture_job" run_case fork_run_same_head_and_branch 0 1
run_case missing_head_branch 1 0 EVENT_HEAD_BRANCH=

# A conflicted pull request has had macos-build withdrawn.
FAKE_MERGEABLE_SEQUENCE="false" run_case conflicted_before_wait 0 0
ATTEMPT="$max_attempts" FAKE_MERGEABLE_SEQUENCE="false" run_case conflicted_at_limit_stays_quiet 0 0
FAKE_MERGEABLE_SEQUENCE="true false" run_case conflicted_during_wait 0 0
FAKE_MERGEABLE_SEQUENCE="null" run_case mergeability_unknown 0 1
FAKE_MERGEABLE_SEQUENCE="true" run_case mergeable_pull_request 0 1

# A run started by another label is skipped and must start no retry job.
retry_if="$(yq -r '.jobs["ops-retry-updater-fixtures"].if' \
  "$scripts_dir/../workflows/macos_updater_fixtures_retry.yml")"
if [[ "$retry_if" != *"github.event.workflow_run.conclusion != 'skipped'"* ]]; then
  echo "FAIL skipped_run_not_retried: the retry job must exclude a skipped run"
  failures=$((failures + 1))
fi

# The expression below is the workflow's literal text.
# shellcheck disable=SC2016
expected_branch='${{ github.event.workflow_run.head_branch }}'
retry_branch="$(yq -r '.jobs["ops-retry-updater-fixtures"].env.EVENT_HEAD_BRANCH' \
  "$scripts_dir/../workflows/macos_updater_fixtures_retry.yml")"
if [[ "$retry_branch" != "$expected_branch" ]]; then
  echo "FAIL head_branch_passed: the retry job must pass the source run's head branch"
  failures=$((failures + 1))
fi

if ((failures)); then
  echo "$failures retry case(s) failed."
  exit 1
fi
echo "MacOS updater fixture retry tests passed."
