#!/usr/bin/env bash
# Runs macos_runner_retry.sh against fixtures with a fake gh, and checks the
# exit status, the messages and whether a job was re-run in each case.
set -euo pipefail

script_dir="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)"
retry_script="$script_dir/macos_runner_retry.sh"
# The bound under test is the one the workflow configures.
max_attempts="$(sed -n 's/^ *MAX_ATTEMPTS: "\([0-9]*\)"$/\1/p' "$script_dir/../workflows/mac_runner_retry.yml")"
if [[ "$max_attempts" != 37 ]]; then
  echo "FAIL the workflow must allow 37 attempts per run, got '$max_attempts'" >&2
  exit 1
fi
temp_dir="$(mktemp -d)"
trap 'rm -rf -- "$temp_dir"' EXIT

fixtures="$temp_dir/fixtures"
fake_bin="$temp_dir/bin"
mkdir -p "$fixtures" "$fake_bin"

HEAD_SHA=6a99bfb2adc47acd90dea89c0e0ad41bb7ed8268
OTHER_SHA=ffffffffffffffffffffffffffffffffffffffff
REPO=teagramhq/teagram-desktop
HEAD_BRANCH=agent/example/0000
CAPACITY_JOB=147928940221
CONCURRENCY_JOB=116631387867
USER_JOB=117438844096

# The fake gh serves files from $FAKE_FIXTURES and logs reruns to $FAKE_LOG.
cat > "$fake_bin/gh" <<'FAKE'
#!/usr/bin/env bash
set -euo pipefail
if [[ "$1" == run && "$2" == rerun ]]; then
  echo "$*" >> "$FAKE_LOG"
  [[ -z "${FAKE_RERUN_FAIL:-}" ]] || exit 1
  exit 0
fi
[[ "$1" == api ]] || { echo "unexpected gh $*" >&2; exit 2; }
endpoint="" jq_expr="" previous=""
for arg in "$@"; do
  [[ "$previous" == --jq ]] && jq_expr="$arg"
  [[ "$arg" == repos/* ]] && endpoint="$arg"
  previous="$arg"
done
case "$endpoint" in
  *"/actions/runs/"*"/jobs"*)
    [[ -z "${FAKE_JOBS_FAIL:-}" ]] || exit 1
    run_part="${endpoint#*actions/runs/}"
    run_part="${run_part%%/*}"
    source_file="$FAKE_FIXTURES/jobs.json"
    if [[ "$run_part" != 48176386698 ]]; then
      source_file="$FAKE_FIXTURES/run-jobs-$run_part.json"
      [[ -f "$source_file" ]] || echo '{"jobs":[]}' > "$source_file"
    fi ;;
  *"/actions/workflows/mac.yml/runs")
    # The first read sees workflow-runs.json. Later reads, after the wait, see the after-wait file if it exists.
    workflow_made=0
    if [[ -f "$FAKE_FIXTURES/workflow.count" ]]; then workflow_made="$(cat "$FAKE_FIXTURES/workflow.count")"; fi
    echo $((workflow_made + 1)) > "$FAKE_FIXTURES/workflow.count"
    source_file="$FAKE_FIXTURES/workflow-runs.json"
    if ((workflow_made > 0)) && [[ -f "$FAKE_FIXTURES/workflow-runs-after-wait.json" ]]; then
      source_file="$FAKE_FIXTURES/workflow-runs-after-wait.json"
    fi ;;
  *"/actions/runs/"*)
    # The first read sees FAKE_CURRENT_ATTEMPT. Later reads, after the wait, see FAKE_ATTEMPT_AFTER_WAIT if set.
    runs_made=0
    if [[ -f "$FAKE_FIXTURES/runs.count" ]]; then runs_made="$(cat "$FAKE_FIXTURES/runs.count")"; fi
    echo $((runs_made + 1)) > "$FAKE_FIXTURES/runs.count"
    attempt="${FAKE_CURRENT_ATTEMPT:-1}"
    if ((runs_made > 0)) && [[ -n "${FAKE_ATTEMPT_AFTER_WAIT:-}" ]]; then attempt="$FAKE_ATTEMPT_AFTER_WAIT"; fi
    printf '{"run_attempt":%s}\n' "$attempt" > "$FAKE_FIXTURES/run.json"
    source_file="$FAKE_FIXTURES/run.json" ;;
  *"/check-runs/"*"/annotations")
    [[ -z "${FAKE_ANN_BAD:-}" ]] || { echo 'not json'; exit 0; }
    check_id="${endpoint#*check-runs/}"
    check_id="${check_id%%/*}"
    source_file="$FAKE_FIXTURES/ann-$check_id.json"
    [[ -f "$source_file" ]] || echo '[]' > "$source_file" ;;
  *"/pulls/"*)
    [[ -z "${FAKE_PR_FAIL:-}" ]] || exit 1
    # The first read sees pull.json. Later reads, after the wait, see pull-after-wait.json if it exists.
    pulls_made=0
    if [[ -f "$FAKE_FIXTURES/pulls.count" ]]; then pulls_made="$(cat "$FAKE_FIXTURES/pulls.count")"; fi
    echo $((pulls_made + 1)) > "$FAKE_FIXTURES/pulls.count"
    source_file="$FAKE_FIXTURES/pull.json"
    if ((pulls_made > 0)) && [[ -f "$FAKE_FIXTURES/pull-after-wait.json" ]]; then
      source_file="$FAKE_FIXTURES/pull-after-wait.json"
    fi ;;
  *) echo "unexpected endpoint $endpoint" >&2; exit 2 ;;
esac
if [[ -n "$jq_expr" ]]; then
  jq -r "$jq_expr" "$source_file"
else
  cat "$source_file"
fi
FAKE
chmod +x "$fake_bin/gh"

job_json() { # id name conclusion runner_id steps_json
  printf '{"id":%s,"name":"%s","conclusion":"%s","runner_id":%s,"runner_name":"","steps":%s,"check_run_url":"https://api.github.com/repos/%s/check-runs/%s"}' \
    "$1" "$2" "$3" "$4" "$5" "$REPO" "$1"
}

# Writes the jobs of the run: the job under test plus one successful macOS job.
write_jobs() { # cancelled_job_json
  printf '{"jobs":[%s,%s]}\n' "$1" \
    "$(job_json 147928993454 'check: macos-pr-approval' success 1000180957 '[{"name":"Clone."}]')" \
    > "$fixtures/jobs.json"
}

# The PR as the API reports it: open, targeting dev, carrying macos-build at the given head.
LABELLED='[{"name":"macos-build"}]'
write_pull() { # head_sha [state] [base] [labels_json]
  printf '{"state":"%s","base":{"ref":"%s"},"labels":%s,"head":{"sha":"%s"}}\n' \
    "${2:-open}" "${3:-dev}" "${4:-$LABELLED}" "$1" > "$fixtures/pull.json"
}

# The runs of the branch: the completed run only, unless a case adds a newer one.
# A run of the branch: id, repository, the PRs it belongs to, its event and its head branch.
run_entry() { # id [repo] [pr|-] [event] [branch]
  local pr="${3-316}" event="${4:-pull_request}" branch="${5:-$HEAD_BRANCH}" prs
  if [[ "$pr" == - ]]; then prs='[]'; else prs="[{\"number\":$pr}]"; fi
  printf '{"id":%s,"event":"%s","head_branch":"%s","head_repository":{"full_name":"%s"},"pull_requests":%s}' \
    "$1" "$event" "$branch" "${2:-$REPO}" "$prs"
}
# A run whose repository and branch are not reported: it cannot be attributed to a group.
unattributed_entry() { # id [event]
  printf '{"id":%s,"event":"%s","head_branch":null,"head_repository":null,"pull_requests":[{"number":316}]}' \
    "$1" "${2:-pull_request}"
}
write_runs() { # file entry...
  local file="$1" joined
  shift
  joined="$(IFS=,; printf '%s' "$*")"
  printf '{"workflow_runs":[%s]}\n' "$joined" > "$file"
}
write_runs "$fixtures/workflow-runs.json" "$(run_entry 48176386698)"

# Annotation text GitHub writes for each cause. The capacity text is from run
# 48176386698. The concurrency text is from a MacOS. job cancelled by a higher
# priority request (branch name shortened). The user text is from a manual cancel,
# with the user name shortened.
CAPACITY_NOTES='[{"annotation_level":"failure","message":"The job was not acquired by Runner of type hosted even after multiple attempts"},{"annotation_level":"notice","message":"Due to capacity constraints, jobs targeting macOS arm64 runners may experience longer queue times."}]'
CONCURRENCY_NOTES='[{"annotation_level":"failure","message":"Canceling since a higher priority waiting request for MacOS.-pr/teagramhq/teagram-desktop/agent/example/0000 exists"}]'
USER_NOTES='[{"annotation_level":"failure","message":"The run was canceled by @user."}]'

failures=0

# run_case name expected_status
run_case() {
  local name="$1" expected="$2" status=0
  : > "$temp_dir/gh.log"
  rm -f "$temp_dir/summary.md" "$fixtures/pulls.count" "$fixtures/runs.count" "$fixtures/workflow.count"
  env PATH="$fake_bin:$PATH" FAKE_FIXTURES="$fixtures" FAKE_LOG="$temp_dir/gh.log" \
    FAKE_PR_FAIL="${FAKE_PR_FAIL:-}" FAKE_JOBS_FAIL="${FAKE_JOBS_FAIL:-}" \
    FAKE_ANN_BAD="${FAKE_ANN_BAD:-}" FAKE_RERUN_FAIL="${FAKE_RERUN_FAIL:-}" \
    FAKE_CURRENT_ATTEMPT="${FAKE_CURRENT_ATTEMPT:-${RUN_ATTEMPT:-1}}" \
    FAKE_ATTEMPT_AFTER_WAIT="${FAKE_ATTEMPT_AFTER_WAIT:-}" \
    GITHUB_REPOSITORY="$REPO" GITHUB_STEP_SUMMARY="$temp_dir/summary.md" \
    RUN_ID=48176386698 RUN_ATTEMPT="${RUN_ATTEMPT:-1}" EVENT_NAME="${EVENT_NAME:-pull_request}" \
    HEAD_BRANCH="$HEAD_BRANCH" \
    EVENT_HEAD_SHA="$HEAD_SHA" PR_NUMBER="${PR_NUMBER-316}" \
    MAX_ATTEMPTS="$max_attempts" RETRY_DELAY_SECONDS=0 \
    bash "$retry_script" > "$temp_dir/out.txt" 2> "$temp_dir/err.txt" || status=$?
  if [[ "$status" != "$expected" ]]; then
    echo "FAIL $name: exit $status, expected $expected" >&2
    cat "$temp_dir/out.txt" "$temp_dir/err.txt" >&2
    failures=$((failures + 1))
  fi
  RESULT_RERUNS="$(wc -l < "$temp_dir/gh.log" | tr -d ' ')"
}

expect_rerun() { # name count
  if [[ "$RESULT_RERUNS" != "$2" ]]; then
    echo "FAIL $1: $RESULT_RERUNS re-run call(s), expected $2" >&2
    failures=$((failures + 1))
  fi
}

expect_text() { # name file text
  if ! grep -qF -- "$3" "$2"; then
    echo "FAIL $1: '$3' not found in $(basename "$2")" >&2
    failures=$((failures + 1))
  fi
}

# Capacity cancel, PR head current: the job is re-run once.
write_jobs "$(job_json "$CAPACITY_JOB" 'MacOS (non-store)' cancelled 0 '[]')"
printf '%s\n' "$CAPACITY_NOTES" > "$fixtures/ann-$CAPACITY_JOB.json"
write_pull "$HEAD_SHA"
run_case retry 0
expect_rerun retry 1
expect_text retry "$temp_dir/gh.log" "--job $CAPACITY_JOB"
expect_text retry "$temp_dir/out.txt" "Re-running job $CAPACITY_JOB"

# Capacity cancel on the last attempt: the run fails, the error reaches stderr and the summary.
RUN_ATTEMPT=36 run_case last-retry 0
expect_rerun last-retry 1

RUN_ATTEMPT=37 run_case exhausted 1
expect_rerun exhausted 0
expect_text exhausted "$temp_dir/err.txt" "::error::Run 48176386698 attempt 37: MacOS (non-store) never got a runner after 37 attempts"
expect_text exhausted "$temp_dir/summary.md" "never got a runner after 37 attempts"

# The pull request moved on: the old run is left alone.
write_pull "$OTHER_SHA"
run_case superseded 0
expect_rerun superseded 0
expect_text superseded "$temp_dir/out.txt" "no longer current"
write_pull "$HEAD_SHA"

# A PR that moves during the 10 minute wait: the decision taken after the wait sees the new head, so nothing is re-run.
write_jobs "$(job_json "$CAPACITY_JOB" 'MacOS (non-store)' cancelled 0 '[]')"
printf '%s\n' "$CAPACITY_NOTES" > "$fixtures/ann-$CAPACITY_JOB.json"
write_pull "$HEAD_SHA"
write_pull "$OTHER_SHA"; mv "$fixtures/pull.json" "$fixtures/pull-after-wait.json"
write_pull "$HEAD_SHA"
run_case moved-during-wait 0
expect_rerun moved-during-wait 0
expect_text moved-during-wait "$temp_dir/out.txt" "no longer needs a retry after the wait"
rm -f "$fixtures/pull-after-wait.json"

# The run gets a newer attempt during the wait (a manual re-run, or a retry from elsewhere):
# this worker stops at its second check and schedules nothing.
write_jobs "$(job_json "$CAPACITY_JOB" 'MacOS (non-store)' cancelled 0 '[]')"
printf '%s\n' "$CAPACITY_NOTES" > "$fixtures/ann-$CAPACITY_JOB.json"
write_pull "$HEAD_SHA"
FAKE_ATTEMPT_AFTER_WAIT=3 run_case attempt-moved-during-wait 0
expect_rerun attempt-moved-during-wait 0
expect_text attempt-moved-during-wait "$temp_dir/out.txt" "is at attempt 3, not 1"

# The run is already past this worker's attempt when it starts: nothing is read or re-run.
FAKE_CURRENT_ATTEMPT=2 run_case attempt-moved-before-start 0
expect_rerun attempt-moved-before-start 0
expect_text attempt-moved-before-start "$temp_dir/out.txt" "is at attempt 2, not 1"

# The approval is withdrawn during the wait: the head is unchanged, but the label is gone.
write_jobs "$(job_json "$CAPACITY_JOB" 'MacOS (non-store)' cancelled 0 '[]')"
printf '%s\n' "$CAPACITY_NOTES" > "$fixtures/ann-$CAPACITY_JOB.json"
write_pull "$HEAD_SHA"
write_pull "$HEAD_SHA" open dev '[]'; mv "$fixtures/pull.json" "$fixtures/pull-after-wait.json"
write_pull "$HEAD_SHA"
run_case label-removed-during-wait 0
expect_rerun label-removed-during-wait 0
expect_text label-removed-during-wait "$temp_dir/out.txt" "no longer needs a retry after the wait"
rm -f "$fixtures/pull-after-wait.json"

# The PR is closed before the worker starts: nothing is re-run.
write_pull "$HEAD_SHA" closed
run_case pr-closed 0
expect_rerun pr-closed 0
expect_text pr-closed "$temp_dir/out.txt" "no longer current"
write_pull "$HEAD_SHA"

# The PR is closed during the wait: nothing is re-run.
write_pull "$HEAD_SHA" open
write_pull "$HEAD_SHA" closed; mv "$fixtures/pull.json" "$fixtures/pull-after-wait.json"
write_pull "$HEAD_SHA"
run_case pr-closed-during-wait 0
expect_rerun pr-closed-during-wait 0
expect_text pr-closed-during-wait "$temp_dir/out.txt" "no longer needs a retry after the wait"
rm -f "$fixtures/pull-after-wait.json"

# A newer run exists on the same head before the worker starts: the older run is not re-run.
printf '{"jobs":[{"name":"MacOS (non-store)","conclusion":null}]}\n' > "$fixtures/run-jobs-48190000000.json"
write_runs "$fixtures/workflow-runs.json" "$(run_entry 48190000000)" "$(run_entry 48176386698)"
run_case newer-run-same-head 0
expect_rerun newer-run-same-head 0
expect_text newer-run-same-head "$temp_dir/out.txt" "no longer current"
write_runs "$fixtures/workflow-runs.json" "$(run_entry 48176386698)"

# A reapplied macos-build label starts a newer run during the wait: the old retry stops.
write_runs "$fixtures/workflow-runs-after-wait.json" "$(run_entry 48190000000)" "$(run_entry 48176386698)"
run_case newer-run-during-wait 0
expect_rerun newer-run-during-wait 0
expect_text newer-run-during-wait "$temp_dir/out.txt" "no longer needs a retry after the wait"
rm -f "$fixtures/workflow-runs-after-wait.json"

# An unrelated label starts a newer run whose build job is skipped: the capacity retry stays eligible.
printf '{"jobs":[{"name":"MacOS","conclusion":"skipped"},{"name":"check: macos-pr-approval","conclusion":"success"}]}\n' \
  > "$fixtures/run-jobs-48190000001.json"
write_runs "$fixtures/workflow-runs.json" "$(run_entry 48176386698)" "$(run_entry 48190000001)"
write_jobs "$(job_json "$CAPACITY_JOB" 'MacOS (non-store)' cancelled 0 '[]')"
printf '%s\n' "$CAPACITY_NOTES" > "$fixtures/ann-$CAPACITY_JOB.json"
write_pull "$HEAD_SHA"
run_case newer-skipped-run-keeps-retry 0
expect_rerun newer-skipped-run-keeps-retry 1
expect_text newer-skipped-run-keeps-retry "$temp_dir/out.txt" "Re-running job $CAPACITY_JOB"

# Newer runs for another branch, or another repository, never count, even with a requested build.
printf '{"jobs":[{"name":"MacOS (non-store)","conclusion":null}]}\n' > "$fixtures/run-jobs-48190000002.json"
printf '{"jobs":[{"name":"MacOS (non-store)","conclusion":null}]}\n' > "$fixtures/run-jobs-48190000003.json"
write_runs "$fixtures/workflow-runs.json" "$(run_entry 48176386698)" \
  "$(run_entry 48190000002 "$REPO" 999 pull_request other/branch)" "$(run_entry 48190000003 other/fork 316)"
run_case newer-other-pr-and-repo-ignored 0
expect_rerun newer-other-pr-and-repo-ignored 1

# A skipped newer run does not hide a later run that does request the build.
printf '{"jobs":[{"name":"MacOS","conclusion":"skipped"}]}\n' > "$fixtures/run-jobs-48190000004.json"
printf '{"jobs":[{"name":"MacOS (non-store)","conclusion":"success"}]}\n' > "$fixtures/run-jobs-48190000005.json"
write_runs "$fixtures/workflow-runs.json" "$(run_entry 48176386698)" \
  "$(run_entry 48190000004)" "$(run_entry 48190000005)"
run_case skipped-then-requested-superseded 0
expect_rerun skipped-then-requested-superseded 0
expect_text skipped-then-requested-superseded "$temp_dir/out.txt" "no longer current"
write_runs "$fixtures/workflow-runs.json" "$(run_entry 48176386698)"

# GitHub matches concurrency group keys case-insensitively: a newer PR run whose branch differs only in case shares the group.
printf '{"jobs":[{"name":"MacOS (non-store)","conclusion":null}]}\n' > "$fixtures/run-jobs-48190000012.json"
write_runs "$fixtures/workflow-runs.json" "$(run_entry 48176386698)" "$(run_entry 48190000012 "$REPO" 316 pull_request "Agent/Example/0000")"
write_jobs "$(job_json "$CAPACITY_JOB" 'MacOS (non-store)' cancelled 0 '[]')"
printf '%s\n' "$CAPACITY_NOTES" > "$fixtures/ann-$CAPACITY_JOB.json"
write_pull "$HEAD_SHA"
run_case mixed-case-pr-run-superseded 0
expect_rerun mixed-case-pr-run-superseded 0
expect_text mixed-case-pr-run-superseded "$temp_dir/out.txt" "no longer current"

# A newer queued PR run whose build job is not listed yet may still request the build: it supersedes.
printf '{"jobs":[]}\n' > "$fixtures/run-jobs-48190000013.json"
write_runs "$fixtures/workflow-runs.json" "$(run_entry 48176386698)" "$(run_entry 48190000013)"
run_case queued-pr-run-without-jobs-superseded 0
expect_rerun queued-pr-run-without-jobs-superseded 0
expect_text queued-pr-run-without-jobs-superseded "$temp_dir/out.txt" "no longer current"
write_runs "$fixtures/workflow-runs.json" "$(run_entry 48176386698)"

# A newer workflow_dispatch build can share the PR group through pull_request_branch: it supersedes.
printf '{"jobs":[{"name":"MacOS (non-store)","conclusion":null}]}\n' > "$fixtures/run-jobs-48190000010.json"
write_runs "$fixtures/workflow-runs.json" "$(run_entry 48176386698)" "$(run_entry 48190000010 "$REPO" - workflow_dispatch)"
write_jobs "$(job_json "$CAPACITY_JOB" 'MacOS (non-store)' cancelled 0 '[]')"
printf '%s\n' "$CAPACITY_NOTES" > "$fixtures/ann-$CAPACITY_JOB.json"
write_pull "$HEAD_SHA"
run_case newer-dispatch-build-superseded 0
expect_rerun newer-dispatch-build-superseded 0
expect_text newer-dispatch-build-superseded "$temp_dir/out.txt" "no longer current"

# A newer dispatch whose build is skipped does not stop the retry.
printf '{"jobs":[{"name":"MacOS","conclusion":"skipped"}]}\n' > "$fixtures/run-jobs-48190000011.json"
write_runs "$fixtures/workflow-runs.json" "$(run_entry 48176386698)" "$(run_entry 48190000011 "$REPO" - workflow_dispatch)"
run_case newer-dispatch-skipped-keeps-retry 0
expect_rerun newer-dispatch-skipped-keeps-retry 1

# A dispatched run is never retried: it can share a PR group through pull_request_branch,
# which the API does not show, so a retry could cancel a current PR run.
write_runs "$fixtures/workflow-runs.json" "$(run_entry 48176386698)" "$(run_entry 48190000010 "$REPO" - workflow_dispatch)"
EVENT_NAME=workflow_dispatch PR_NUMBER='' run_case dispatch-run-superseded 0
expect_rerun dispatch-run-superseded 0
expect_text dispatch-run-superseded "$temp_dir/out.txt" "not retrying it"
write_runs "$fixtures/workflow-runs.json" "$(run_entry 48176386698)"
EVENT_NAME=workflow_dispatch PR_NUMBER='' run_case dispatch-run-not-retried 0
expect_rerun dispatch-run-not-retried 0
expect_text dispatch-run-not-retried "$temp_dir/out.txt" "not retrying it"

# A dispatch retry superseded by a newer pull_request run on the same group: still never retried.
printf '{"jobs":[{"name":"MacOS (non-store)","conclusion":null}]}\n' > "$fixtures/run-jobs-48190000014.json"
write_runs "$fixtures/workflow-runs.json" "$(run_entry 48176386698)" "$(run_entry 48190000014)"
EVENT_NAME=workflow_dispatch PR_NUMBER='' run_case dispatch-retry-superseded-by-pr-run 0
expect_rerun dispatch-retry-superseded-by-pr-run 0
expect_text dispatch-retry-superseded-by-pr-run "$temp_dir/out.txt" "not retrying it"
write_runs "$fixtures/workflow-runs.json" "$(run_entry 48176386698)"

# A newer pull request run that cannot be attributed to a repository or branch counts as superseding.
printf '{"jobs":[{"name":"MacOS (non-store)","conclusion":null}]}\n' > "$fixtures/run-jobs-48190000030.json"
write_runs "$fixtures/workflow-runs.json" "$(run_entry 48176386698)" "$(unattributed_entry 48190000030)"
write_jobs "$(job_json "$CAPACITY_JOB" 'MacOS (non-store)' cancelled 0 '[]')"
printf '%s\n' "$CAPACITY_NOTES" > "$fixtures/ann-$CAPACITY_JOB.json"
write_pull "$HEAD_SHA"
run_case unattributed-pr-run-superseded 0
expect_rerun unattributed-pr-run-superseded 0
expect_text unattributed-pr-run-superseded "$temp_dir/out.txt" "no longer current"

# An unattributed newer run whose build is skipped does not stop the retry.
printf '{"jobs":[{"name":"MacOS","conclusion":"skipped"}]}\n' > "$fixtures/run-jobs-48190000031.json"
write_runs "$fixtures/workflow-runs.json" "$(run_entry 48176386698)" "$(unattributed_entry 48190000031)"
run_case unattributed-skipped-keeps-retry 0
expect_rerun unattributed-skipped-keeps-retry 1

# An unattributed push run shares the dev seed group, so a dev push retry is superseded by it.
printf '{"jobs":[{"name":"MacOS (non-store)","conclusion":null}]}\n' > "$fixtures/run-jobs-48190000032.json"
write_runs "$fixtures/workflow-runs.json" "$(run_entry 48176386698)" "$(unattributed_entry 48190000032 push)"
EVENT_NAME=push PR_NUMBER='' run_case unattributed-push-run-superseded 0
expect_rerun unattributed-push-run-superseded 0
expect_text unattributed-push-run-superseded "$temp_dir/out.txt" "superseded by newer run 48190000032"
write_runs "$fixtures/workflow-runs.json" "$(run_entry 48176386698)"

# Too many newer runs to check safely: the step stops and re-runs nothing.
entries=()
for i in $(seq 1 100); do entries+=("$(run_entry $((48190000100 + i)) other/fork 999)"); done
write_runs "$fixtures/workflow-runs.json" "${entries[@]}"
run_case too-many-newer-runs 1
expect_rerun too-many-newer-runs 0
expect_text too-many-newer-runs "$temp_dir/err.txt" "Too many MacOS. runs"
write_runs "$fixtures/workflow-runs.json" "$(run_entry 48176386698)"

# A dev push run has no PR, so no head is read and the job is re-run. The PR head here
# points elsewhere, so a wrong pull_request check would skip the re-run.
write_jobs "$(job_json "$CAPACITY_JOB" 'MacOS (non-store)' cancelled 0 '[]')"
write_pull "$OTHER_SHA"
PR_NUMBER='' EVENT_NAME=push run_case push-retry 0
expect_rerun push-retry 1
expect_text push-retry "$temp_dir/gh.log" "--job $CAPACITY_JOB"
write_pull "$HEAD_SHA"

# Push and schedule runs of dev share seed/dev: a newer pending one supersedes the older retry.
write_jobs "$(job_json "$CAPACITY_JOB" 'MacOS (non-store)' cancelled 0 '[]')"
printf '%s\n' "$CAPACITY_NOTES" > "$fixtures/ann-$CAPACITY_JOB.json"
printf '{"jobs":[{"name":"MacOS (non-store)","conclusion":null}]}\n' > "$fixtures/run-jobs-48190000020.json"
write_runs "$fixtures/workflow-runs.json" "$(run_entry 48176386698 "$REPO" - push dev)" \
  "$(run_entry 48190000020 "$REPO" - schedule dev)"
PR_NUMBER='' EVENT_NAME=push HEAD_BRANCH=dev run_case newer-seed-superseded 0
expect_rerun newer-seed-superseded 0
expect_text newer-seed-superseded "$temp_dir/out.txt" "superseded by newer run 48190000020"

# A newer dispatch is not in seed/dev, so it does not stop the dev push retry.
printf '{"jobs":[{"name":"MacOS (non-store)","conclusion":null}]}\n' > "$fixtures/run-jobs-48190000021.json"
write_runs "$fixtures/workflow-runs.json" "$(run_entry 48176386698 "$REPO" - push dev)" \
  "$(run_entry 48190000021 "$REPO" - workflow_dispatch dev)"
PR_NUMBER='' EVENT_NAME=push HEAD_BRANCH=dev run_case dispatch-does-not-supersede-push 0
expect_rerun dispatch-does-not-supersede-push 1
expect_text dispatch-does-not-supersede-push "$temp_dir/out.txt" "Re-running job $CAPACITY_JOB"

# A newer push on another branch is in another group, so it does not stop the dev push retry.
printf '{"jobs":[{"name":"MacOS (non-store)","conclusion":null}]}\n' > "$fixtures/run-jobs-48190000022.json"
write_runs "$fixtures/workflow-runs.json" "$(run_entry 48176386698 "$REPO" - push dev)" \
  "$(run_entry 48190000022 "$REPO" - push other/branch)"
PR_NUMBER='' EVENT_NAME=push HEAD_BRANCH=dev run_case newer-push-other-branch-ignored 0
expect_rerun newer-push-other-branch-ignored 1
write_runs "$fixtures/workflow-runs.json" "$(run_entry 48176386698)"

# The dependency artifact build of a dev push or nightly run is cancelled for lack of a
# runner, which leaves MacOS skipped (run 52556982810). Re-running that job also re-runs
# the jobs that need it.
write_jobs "$(job_json "$CAPACITY_JOB" 'build: macos-deps-artifact' cancelled 0 '[]'),$(job_json 162624714369 MacOS skipped null '[]')"
printf '%s\n' "$CAPACITY_NOTES" > "$fixtures/ann-$CAPACITY_JOB.json"
for event in push schedule; do
  write_runs "$fixtures/workflow-runs.json" "$(run_entry 48176386698 "$REPO" - "$event" dev)"
  PR_NUMBER='' EVENT_NAME="$event" HEAD_BRANCH=dev run_case "deps-$event-retry" 0
  expect_rerun "deps-$event-retry" 1
  expect_text "deps-$event-retry" "$temp_dir/gh.log" "--job $CAPACITY_JOB"
done

RUN_ATTEMPT=37 PR_NUMBER='' EVENT_NAME=schedule HEAD_BRANCH=dev run_case deps-exhausted 1
expect_rerun deps-exhausted 0
expect_text deps-exhausted "$temp_dir/summary.md" "build: macos-deps-artifact never got a runner after 37 attempts"

# A newer dev run that is still building dependencies, or lost that build to a capacity
# cancel, holds the group: the older run is not re-run.
write_runs "$fixtures/workflow-runs.json" "$(run_entry 48176386698 "$REPO" - push dev)" \
  "$(run_entry 48190000040 "$REPO" - schedule dev)"
for jobs in \
  '{"name":"build: macos-deps-artifact","conclusion":null}' \
  '{"name":"build: macos-deps-artifact","conclusion":"cancelled"},{"name":"MacOS","conclusion":"skipped"}' \
  '{"name":"build: macos-deps-artifact","conclusion":"skipped"}'; do
  printf '{"jobs":[%s]}\n' "$jobs" > "$fixtures/run-jobs-48190000040.json"
  PR_NUMBER='' EVENT_NAME=push HEAD_BRANCH=dev run_case deps-newer-seed-superseded 0
  expect_rerun deps-newer-seed-superseded 0
  expect_text deps-newer-seed-superseded "$temp_dir/out.txt" "superseded by newer run 48190000040"
done
write_runs "$fixtures/workflow-runs.json" "$(run_entry 48176386698)"

# Concurrency cancel with real GitHub text: not retried.
write_jobs "$(job_json "$CONCURRENCY_JOB" 'MacOS (non-store)' cancelled 0 '[]')"
printf '%s\n' "$CONCURRENCY_NOTES" > "$fixtures/ann-$CONCURRENCY_JOB.json"
run_case concurrency 0
expect_rerun concurrency 0
expect_text concurrency "$temp_dir/out.txt" "MacOS (non-store) (job $CONCURRENCY_JOB): Canceling since a higher priority"

# GitHub rewords the capacity annotation: nothing is re-run, and the notice shows the text it did not match.
write_jobs "$(job_json "$CAPACITY_JOB" 'MacOS (non-store)' cancelled 0 '[]')"
printf '%s\n' '[{"annotation_level":"failure","message":"Runner capacity was unavailable for this job."}]' > "$fixtures/ann-$CAPACITY_JOB.json"
run_case reworded-capacity-annotation 0
expect_rerun reworded-capacity-annotation 0
expect_text reworded-capacity-annotation "$temp_dir/out.txt" "Runner capacity was unavailable for this job."
printf '%s\n' "$CAPACITY_NOTES" > "$fixtures/ann-$CAPACITY_JOB.json"

# User cancel with real GitHub text: not retried.
write_jobs "$(job_json "$USER_JOB" 'MacOS (non-store)' cancelled 0 '[]')"
printf '%s\n' "$USER_NOTES" > "$fixtures/ann-$USER_JOB.json"
run_case user-cancel 0
expect_rerun user-cancel 0

# A job with a capacity annotation that got a runner is not retried.
write_jobs "$(job_json "$CAPACITY_JOB" 'MacOS (non-store)' cancelled 1000147515 '[{"name":"Clone."}]')"
printf '%s\n' "$CAPACITY_NOTES" > "$fixtures/ann-$CAPACITY_JOB.json"
run_case ran-then-cancelled 0
expect_rerun ran-then-cancelled 0

# Error paths: each message must reach stderr, and nothing is re-run.
write_jobs "$(job_json "$CAPACITY_JOB" 'MacOS (non-store)' cancelled 0 '[]')"
printf '%s\n' "$CAPACITY_NOTES" > "$fixtures/ann-$CAPACITY_JOB.json"
FAKE_PR_FAIL=1 run_case pr-head-unreadable 1
expect_rerun pr-head-unreadable 0
expect_text pr-head-unreadable "$temp_dir/err.txt" "Could not read PR 316"

PR_NUMBER=abc run_case malformed-pr-number 1
expect_rerun malformed-pr-number 0
expect_text malformed-pr-number "$temp_dir/err.txt" "without a PR number"

FAKE_JOBS_FAIL=1 run_case jobs-unreadable 1
expect_rerun jobs-unreadable 0
expect_text jobs-unreadable "$temp_dir/err.txt" "Could not read the jobs of run 48176386698"

FAKE_ANN_BAD=1 run_case annotations-unreadable 1
expect_rerun annotations-unreadable 0
expect_text annotations-unreadable "$temp_dir/err.txt" "Could not read the annotations of job $CAPACITY_JOB"

FAKE_RERUN_FAIL=1 run_case rerun-refused 1
expect_rerun rerun-refused 1
expect_text rerun-refused "$temp_dir/err.txt" "Could not re-run job $CAPACITY_JOB"
if grep -qF "Re-ran" "$temp_dir/summary.md" 2>/dev/null; then
  echo "FAIL rerun-refused: summary says the job was re-run" >&2
  failures=$((failures + 1))
fi

if ((failures)); then
  echo "macOS runner retry script tests failed: $failures" >&2
  exit 1
fi
echo "macOS runner retry script tests passed."
