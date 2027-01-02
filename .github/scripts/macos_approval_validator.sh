#!/usr/bin/env bash
# Usage: macos_approval_validator.sh <mac_pr_approval.yml from a PR head>
# Succeeds when that workflow still cancels superseded MacOS. builds and clears
# their approval on a branch push. Otherwise names the first failed check and
# exits non-zero. It only reads the file and never runs anything from it.
# The required fragments are literal text, not expansions.
# shellcheck disable=SC2016
set -euo pipefail

reject() {
  echo "macOS approval validator: failed check '$1'."
  exit 1
}

workflow_file="$1"
yq '.' "$workflow_file" >/dev/null || reject workflow-yaml

push_branches="$(yq -r '.on.push.branches[]? // ""' "$workflow_file")" || reject push-branches
push_branch_count="$(yq -r '.on.push.branches | length' "$workflow_file")" || reject push-branches
[[ "$push_branch_count" == 1 ]] || reject push-branches
grep -Fxq '**' <<< "$push_branches" || reject push-branches
push_branches_ignore="$(yq -r '.on.push["branches-ignore"][]? // ""' "$workflow_file")" || reject push-branches-ignore
[[ -z "$push_branches_ignore" ]] || reject push-branches-ignore
push_paths="$(yq -r '.on.push.paths[]? // ""' "$workflow_file")" || reject push-paths
[[ -z "$push_paths" ]] || reject push-paths
push_paths_ignore="$(yq -r '.on.push["paths-ignore"][]? // ""' "$workflow_file")" || reject push-paths-ignore
[[ -z "$push_paths_ignore" ]] || reject push-paths-ignore

job_runner="$(yq -r '.jobs["ops-clear-macos-approval"]["runs-on"] // ""' "$workflow_file")" || reject cleanup-job-runner
job_runner_type="$(yq -r '.jobs["ops-clear-macos-approval"]["runs-on"] | tag' "$workflow_file")" || reject cleanup-job-runner
[[ "$job_runner_type" == '!!str' ]] || reject cleanup-job-runner
[[ "$job_runner" == ubuntu-26.04 ]] || reject cleanup-job-runner
job_if="$(yq -r '.jobs["ops-clear-macos-approval"].if // ""' "$workflow_file")" || reject cleanup-job-if
if [[ "$job_if" != "github.event_name == 'push' || github.event.pull_request.head.repo.full_name == github.repository" \
    && "$job_if" != "github.event_name == 'push' || github.event_name == 'schedule' || github.event.pull_request.head.repo.full_name == github.repository" ]]; then
  reject cleanup-job-if
fi
actions_permission="$(yq -r '.jobs["ops-clear-macos-approval"].permissions.actions // ""' "$workflow_file")" || reject actions-permission
[[ "$actions_permission" == write ]] || reject actions-permission
pull_requests_permission="$(yq -r '.jobs["ops-clear-macos-approval"].permissions["pull-requests"] // ""' "$workflow_file")" || reject pull-requests-permission
[[ "$pull_requests_permission" == write ]] || reject pull-requests-permission

cleanup_step_count="$(yq -r '[.jobs["ops-clear-macos-approval"].steps[]? | select(.name == "Cancel superseded MacOS. builds and clear their approval.")] | length' "$workflow_file")" || reject cleanup-step-name
[[ "$cleanup_step_count" == 1 ]] || reject cleanup-step-name
cleanup_step_if="$(yq -r '[.jobs["ops-clear-macos-approval"].steps[]? | select(.name == "Cancel superseded MacOS. builds and clear their approval.")][0].if // ""' "$workflow_file")" || reject cleanup-step-if
[[ "$cleanup_step_if" == "github.event_name != 'push' || github.ref_name != 'dev'" ]] || reject cleanup-step-if
for input in GH_TOKEN HEAD_REF HEAD_REPOSITORY HEAD_SHA PR_NUMBER; do
  value="$(WORKFLOW_ENV_KEY="$input" yq -r '[.jobs["ops-clear-macos-approval"].steps[]? | select(.name == "Cancel superseded MacOS. builds and clear their approval.")][0].env[strenv(WORKFLOW_ENV_KEY)] // ""' "$workflow_file")" || reject "cleanup-step-env $input"
  case "$input" in
    GH_TOKEN) expression='{{ github.token }}' ;;
    HEAD_REF) expression='{{ github.event.pull_request.head.ref || github.ref_name }}' ;;
    HEAD_REPOSITORY) expression='{{ github.event.pull_request.head.repo.full_name || github.repository }}' ;;
    HEAD_SHA) expression='{{ github.event.pull_request.head.sha || github.sha }}' ;;
    PR_NUMBER) expression="{{ github.event.pull_request.number || '' }}" ;;
  esac
  expected="$(printf '%s%s' '$' "$expression")"
  [[ "$value" == "$expected" ]] || reject "cleanup-step-env $input"
done
cleanup_run="$(yq -r '[.jobs["ops-clear-macos-approval"].steps[]? | select(.name == "Cancel superseded MacOS. builds and clear their approval.")][0].run // ""' "$workflow_file")" || reject cleanup-step-run
for required_fragment in \
  'gh api -X GET "repos/$GITHUB_REPOSITORY/pulls"' \
  'head="${HEAD_REPOSITORY%%/*}:$HEAD_REF"' \
  '.head.repo.full_name == $repo' \
  '.head.ref == $ref' \
  '.base.ref == "dev"' \
  'actions/workflows/mac.yml/runs' \
  'gh api -X POST "repos/$GITHUB_REPOSITORY/actions/runs/$run_id/cancel"' \
  'gh api -X DELETE "repos/$GITHUB_REPOSITORY/issues/$PR_NUMBER/labels/macos-build"'; do
  grep -Fq -- "$required_fragment" <<< "$cleanup_run" || reject "cleanup-step-run: $required_fragment"
done
