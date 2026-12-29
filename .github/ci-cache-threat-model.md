# CI cache credential boundaries

## Trusted refs and Linux dependency image publisher

The publisher runs only for pushes to `dev` in `teagramhq/teagram-desktop` and
checks out that trusted commit. Pull request workflows cannot invoke its write
token or choose the image tag. The tag is derived from the tracked Linux
dependency recipe, and the job receives only `contents: read` and
`packages: write`. Pull request Linux jobs receive `packages: read` only.

## Post-merge Linux build

`Linux.` runs on the `dev` push itself, never from `workflow_run`. A
`workflow_run` build ran in the default-branch context: its check attached to
the current `dev` head while it checked out the source run's commit, and its
cache token could not write the `dev` scope. On the push, the check, the
checkout and the cache scope all belong to the pushed commit, and the build
fails before compiling unless the checked-out commit is `GITHUB_SHA`.

The publisher is the `publish-linux-deps-image` job of the same run, and the
build waits for it, so the build pulls the image of its own recipe. It is the
only job with `packages: write`. The build saves the compiler cache only when the
run is not a pull request and its ref is `refs/heads/dev`: a push to `dev`,
the nightly schedule, or a manual dispatch on `dev`. Each of those runs
trusted `dev` code. Pull request builds restore that cache and never save.

## macOS dependency artifact publisher

The `check-macos-deps-artifact` inspection job runs on `ubuntu-latest` only for
a push or schedule on `dev` in `teagramhq/teagram-desktop`. It checks out that
trusted ref, tags the GHCR artifact with the hash of the tracked macOS dependency
recipe, and reports whether the tag already exists. It receives `packages: read`
only.

The `build-macos-deps-artifact` job runs on macOS only when the inspection
reports a missing tag. It is the only job with `packages: write`; it restores
the matching legacy cache or builds the macOS dependencies, then publishes the
artifact. Pull request builds cannot publish a package. The macOS build,
packaged build, updater fixtures, and manual unit-feedback jobs receive
`packages: read` only.

The `ops-prune-macos-libraries` job runs on `ubuntu-latest` after an artifact hit or
a successful publish. Its `actions: write` token is used only to delete legacy
`macOS-libs-` Actions cache entries. Those caches are no longer written by any
macOS workflow. Consumers read a matching legacy cache only when the GHCR
artifact is missing. The publisher can use the old cache to seed the first
artifact, then the prune job deletes every legacy entry. Only trusted dev runs
can publish package contents.

## Manual feedback lanes

`Unit feedback.` and `MacOS unit feedback.` are dispatched on `dev` but build
a selected feature ref, so that ref's preparation and configure code runs
with the `dev` cache token. Both workflows set `cache-mode: read`: the cache
service refuses any save, so a feature ref cannot plant or overwrite entries
that trusted `dev` builds restore, whatever code it runs. Neither workflow
contains a save step, and `test_ci_cache_contract.sh` fails if either regains
cache write access. The Linux lane pulls the dependency image `dev`'s
publisher pushed for the ref's recipe with `packages: read`; on a missing tag
it builds the image locally and never pushes it. MacOS unit feedback uses
`packages: read` to pull the matching macOS dependency artifact, then tries a
read-only legacy cache before building dependencies locally.

## Actions cache cleanup

The `pull_request_target` cleanup runs only when a PR closes. It does not check
out, download, or execute PR code. Its only PR-derived input is GitHub's
numeric PR number, validated before it is used to construct the exact
`refs/pull/<number>/merge` cache scope. It does not use the PR title, body,
branch name, labels, or head repository in a shell command. Its job token has
`actions: write` and no contents or package permissions; it deletes caches
only from that PR merge ref.

The dev cache cleanup runs after a completed `MacOS.` or `MacOS Packaged.`
workflow, since either can save a dev compiler cache. It verifies
that GitHub reports both the source branch as `dev` and the source repository
as this repository. It does not check out or run source-workflow artifacts.
Its `actions: write` token is used only to list and delete cache IDs returned
for the exact `refs/heads/dev` ref and the `macOS-arm64-ccache-dev-` key
prefix. It keeps the newest entry of each profile, including the unprofiled
key `MacOS Packaged.` saves. PR-controlled workflow runs fail the source validation and cannot
select a cache key or ID.

The trusted `ops-prune-macos-libraries` job deletes the legacy `macOS-libs-`
cache entries from every ref only after the matching GHCR artifact is present.
This frees the former 9 GB dependency cache before the app build saves its
compiler cache. Pull request workflows have no write access to Actions caches
or packages, so they cannot delete caches or publish artifacts.

A completed `Linux.` run triggers a separate job with the same source
validation and token scope. It lists only the `Linux-tdesktop-default-` key
prefix on `refs/heads/dev`, keeps the newest entry, and deletes the older
ones. Each run ID-keyed save on `dev` otherwise stays until eviction. The
Linux dependency image lives in GHCR, not the Actions cache, so this job never
touches it.

Cache deletion can cause a later build to compile more work. It cannot change
source, packages, or deployed binaries; caches are reproducible. Reverting
the workflow change restores the previous cleanup behavior, while a missed
cache can be regenerated by the next trusted build.

## macOS runner retry

`mac_runner_retry.yml` runs through `workflow_run` after each `MacOS.` run. It
checks out the default branch only, so the decision script is never taken from
a pull request. Its one write is `gh run rerun --job` on a `MacOS (...)` job or
the `build: macos-deps-artifact` job of the run that GitHub cancelled before a
runner was assigned, at most 37 attempts per run. Re-running the dependency
build also runs the jobs that need it, `ops: prune-macos-libraries` and `MacOS`,
which were skipped on the cancelled attempt. They run from the same commit, event
and declared permissions as a first attempt. It holds
`actions: write`, `checks: read` and `pull-requests: read`, plus `contents: read`
for the default-branch checkout. It holds no cache or package token. It accepts
runs from this repository on `dev` and
same-repository pull requests; forks and other branches are refused.

### Re-running a same-repository pull request run

`gh run rerun --job` re-runs the job from the original run's commit, with that
run's event, token and secrets. The workflow code that runs is therefore the
pull request's own, as it did on the first attempt. The retry job never checks
out or executes that code; it only asks GitHub to run the job again.

What this grants: a same-repository pull request can already run its own
workflows with the same token and secrets. A re-run adds no token, secret or
permission beyond what the first attempt had, so a pull request cannot use a
retry to reach a credential it could not already reach. The job must also have
been cancelled before a runner was assigned, which a pull request author cannot
cause on demand.

Gates before every re-run, checked at the first decision and again after the
wait: the pull request is open, targets `dev`, carries `macos-build`, its head
is the run's head, and no newer `MacOS.` run exists on its branch. A pull request
that fails any of these is not re-run.

If the Security Reviewer does not accept this reasoning, the fallback is to refuse
`pull_request` runs in this job. That drops retries for pull request label runs
and keeps retries for `dev` only.

## Updater fixture retry

`MacOS updater fixtures.` runs its job only when `macos-build` is added to a
pull request, so fork code reaches a Mac only after a maintainer adds the
label. A run started by another label skips the job, under another name and in
a concurrency group of its own. A push also skips the job, but shares the pull
request's group, so it cancels the older head's run; this is what stops a fork
PR's run, because `mac_pr_approval.yml` leaves forks alone. That workflow also
cancels the unfinished fixture runs of older and conflicted same-repository
heads, as it does for `MacOS.`. A fork push that conflicts, or that still
waits for workflow approval, starts no run and leaves the older one going.

A completed `MacOS updater fixtures.` run that was not skipped starts
`ops-retry-updater-fixtures`. It applies the same source validation: the run
must come from this repository and either from `dev` or from a same-repository
pull request. Fork and other branch runs are refused before anything else
runs.

The job checks out only the default branch, with `persist-credentials: false`,
and runs `.github/scripts/macos_updater_fixtures_retry.sh` from that checkout.
A pull request cannot change the script or the workflow that re-runs its jobs.
The retry job's token holds `actions: write`, to re-run one cancelled fixture
job of the source run, plus read access to checks and pull requests. The retry
job itself never checks out or executes pull request code.

The capacity-cancelled source attempt ran no steps, so no pull request code
ran in it. The re-run is the first execution of that attempt's pull request
code. `gh run rerun` runs the fixture job again from the same pull request
merge commit and the same workflow file. The source run's event already
authorised this job, so the retry adds no trigger the workflow did not have.
The re-run gets a fresh `GITHUB_TOKEN` with the workflow's declared
permissions, `contents: read` and `packages: read`. The source workflow
declares no other permissions and reads no other secret: its only secret use
is `GITHUB_TOKEN` for the GHCR login. Fork runs are refused, so no fork code
is run. Verified on #314: run 48186613995 attempt 2 has event `pull_request`,
head `08d1f9a`, the same job name, and succeeded.

The script re-runs a job only when all of these hold: the job is named `test:
updater-fixtures (`, it was cancelled with no steps, GitHub's annotation says
it was not acquired by a hosted runner, the PR head still equals the source
run's head, the PR has no merge conflict (unknown mergeability does not stop
it), and no newer run of that PR at that head holds the fixture job. The PR's
runs are those of its head branch, so a run of another PR at the same commit
does not count. The last three are checked before and after a wait. A newer
run skipped for another label does not count; one that has not created its
jobs is polled, and the script fails if it stays so. The run list is read
again until it holds no run left to look up, and the PR and the source attempt
are checked again before each repeat. The run lookup can only stop a retry,
never choose the run to re-run. A newer run that starts after the last lookup
is not seen and can still be cancelled by the re-run; that gap is one API call
wide. The job list is read from the triggering attempt, and the retry stops
when that attempt is no longer the run's latest, both before the wait and
immediately before queueing. A delayed event for an older attempt is therefore
stopped whenever a newer attempt exists at either check. The race remains: a
newer attempt that starts between the last check and `gh run rerun` is not
seen, so the check narrows the window to that one API call and does not close
it. At most 37 attempts are allowed per run: 36 automatic retries, each after
a 10 minute wait, so at least 6 hours of capacity cancels. A failed API call
stops the script with an error, so the run stays red instead of silently
skipping the retry.
