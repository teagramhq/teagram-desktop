#!/usr/bin/env python3
from __future__ import annotations

import importlib.util
import pathlib
import unittest

SCRIPT = pathlib.Path(__file__).with_name("macos_runner_retry.py")
spec = importlib.util.spec_from_file_location("macos_runner_retry", SCRIPT)
retry = importlib.util.module_from_spec(spec)
spec.loader.exec_module(retry)

CAPACITY = {
    "message": "The job was not acquired by Runner of type hosted even after multiple attempts",
    "annotation_level": "failure",
}
NOTICE = {
    "message": "Due to capacity constraints, jobs targeting macOS arm64 runners may experience longer queue times.",
    "annotation_level": "notice",
}
HEAD = "6a99bfb2adc47acd90dea89c0e0ad41bb7ed8268"


def job(job_id, name="MacOS (non-store)", **overrides):
    # Shape of a GitHub Actions job that never got a runner (run 48176386698).
    fields = {
        "id": job_id,
        "name": name,
        "conclusion": "cancelled",
        "runner_id": 0,
        "runner_name": "",
        "steps": [],
    }
    fields.update(overrides)
    return fields


def run(jobs, annotations, run_attempt=1, current_head=HEAD, max_attempts=3):
    return retry.decide(
        jobs,
        {str(job_id): notes for job_id, notes in annotations.items()},
        run_attempt,
        max_attempts,
        HEAD,
        current_head,
    )


class DecideTest(unittest.TestCase):
    def test_retries_a_runner_acquisition_cancel(self):
        result = run([job(1)], {1: [CAPACITY, NOTICE]})
        self.assertEqual(result["decision"], "retry")
        self.assertEqual(result["job_ids"], [1])
        self.assertEqual(result["job_names"], ["MacOS (non-store)"])

    def test_retries_the_dependency_artifact_build(self):
        # A cancelled dependency build leaves the MacOS job skipped (run 52556982810).
        jobs = [
            job(1, name="build: macos-deps-artifact"),
            job(2, name="MacOS", conclusion="skipped", runner_id=None),
        ]
        result = run(jobs, {1: [CAPACITY, NOTICE]})
        self.assertEqual(result["decision"], "retry")
        self.assertEqual(result["job_ids"], [1])

    def test_skips_a_dependency_build_that_got_a_runner(self):
        ran = job(1, name="build: macos-deps-artifact", runner_id=1000180957, steps=[{"name": "Clone."}])
        self.assertEqual(run([ran], {1: [CAPACITY]})["decision"], "none")

    def test_skips_a_job_that_got_a_runner(self):
        # A job that ran on a runner and was then cancelled is never retried.
        result = run(
            [job(1, runner_id=1000180957, runner_name="GitHub Actions 1000180957", steps=[{"name": "Clone."}])],
            {1: [CAPACITY]},
        )
        self.assertEqual(result["decision"], "none")

    def test_skips_a_concurrency_cancel(self):
        # Real annotation from a MacOS. job cancelled by a higher priority request
        # (run 38795701531, check 116631387867), branch name shortened.
        concurrency = {
            "annotation_level": "failure",
            "message": "Canceling since a higher priority waiting request for MacOS.-pr/teagramhq/teagram-desktop/agent/example/0000 exists",
        }
        result = run([job(1)], {1: [concurrency]})
        self.assertEqual(result["decision"], "none")

    def test_skips_a_user_cancel(self):
        # Real annotation from a job cancelled by a user (check 117438844096).
        user = {"annotation_level": "failure", "message": "The run was canceled by @user."}
        result = run([job(1)], {1: [user]})
        self.assertEqual(result["decision"], "none")

    def test_skips_a_job_without_annotations(self):
        result = run([job(1)], {})
        self.assertEqual(result["decision"], "none")
        self.assertEqual(
            result["unmatched"],
            [{"job_id": 1, "job_name": "MacOS (non-store)", "annotations": []}],
        )

    def test_reports_a_reworded_capacity_annotation_as_unmatched(self):
        reworded = {"annotation_level": "failure", "message": "Runner capacity was unavailable for this job."}
        result = run([job(1)], {1: [reworded]})
        self.assertEqual(result["decision"], "none")
        self.assertEqual(result["unmatched"][0]["annotations"], [reworded["message"]])

    def test_skips_a_failed_job(self):
        result = run([job(1, conclusion="failure")], {1: [CAPACITY]})
        self.assertEqual(result["decision"], "none")

    def test_ignores_jobs_outside_the_macos_build(self):
        result = run([job(1, name="test: libiconv (macos-arm64)")], {1: [CAPACITY]})
        self.assertEqual(result["decision"], "none")
        result = run([job(2, name="check: macos-pr-approval")], {2: [CAPACITY]})
        self.assertEqual(result["decision"], "none")

    def test_ignores_skipped_jobs_in_the_same_run(self):
        skipped = job(3, name="check: macos-deps-artifact", conclusion="skipped", runner_id=None, steps=[])
        result = run([skipped, job(1)], {1: [CAPACITY]})
        self.assertEqual(result["decision"], "retry")
        self.assertEqual(result["job_ids"], [1])

    def test_exhausts_after_the_last_attempt(self):
        result = run([job(1)], {1: [CAPACITY]}, run_attempt=3, max_attempts=3)
        self.assertEqual(result["decision"], "exhausted")
        self.assertEqual(result["job_ids"], [1])

    def test_retries_on_the_second_attempt(self):
        result = run([job(1)], {1: [CAPACITY]}, run_attempt=2, max_attempts=3)
        self.assertEqual(result["decision"], "retry")

    def test_superseded_pull_request_is_not_retried(self):
        newer = "0" * 40
        result = run([job(1)], {1: [CAPACITY]}, current_head=newer)
        self.assertEqual(result["decision"], "superseded")

    def test_no_head_check_for_push_runs(self):
        result = run([job(1)], {1: [CAPACITY]}, current_head="")
        self.assertEqual(result["decision"], "retry")

    def test_closed_or_unlabelled_pull_request_is_not_retried(self):
        # Closing the PR, retargeting it or removing macos-build leaves the head unchanged,
        # so the decision must not rely on the head alone.
        result = retry.decide(
            [job(1)], {"1": [CAPACITY]}, 1, 3, HEAD, HEAD, pr_current=False
        )
        self.assertEqual(result["decision"], "superseded")

    def test_newer_run_on_the_same_head_is_not_retried(self):
        # A reapplied macos-build label starts a newer run at the same head. It shares the
        # PR concurrency group, so this retry must not run.
        result = retry.decide(
            [job(1)], {"1": [CAPACITY]}, 1, 3, HEAD, HEAD, newer_run=True
        )
        self.assertEqual(result["decision"], "superseded")

    def test_current_pull_request_without_newer_run_is_retried(self):
        result = retry.decide([job(1)], {"1": [CAPACITY]}, 1, 3, HEAD, HEAD, pr_current=True, newer_run=False)
        self.assertEqual(result["decision"], "retry")


if __name__ == "__main__":
    unittest.main()
