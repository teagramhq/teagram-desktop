#!/usr/bin/env python3
"""Decide whether a MacOS. run has a macOS job that GitHub cancelled before
it got a hosted runner, so the retry workflow may re-run that job.

A job qualifies only when all of these hold:
- it is a `MacOS (...)` job or the `build: macos-deps-artifact` job,
- it was cancelled,
- it never got a runner and ran no steps,
- GitHub's own annotation says the job was not acquired by a runner.

A user cancel, a concurrency cancel or a job that ran a step never matches,
because GitHub does not write the runner-acquisition annotation for them.
"""

from __future__ import annotations

import argparse
import json
import sys

JOB_PREFIX = "MacOS ("
DEPS_JOB = "build: macos-deps-artifact"
CAPACITY_MESSAGE = "was not acquired by Runner of type hosted"


def is_runner_less_cancel(job: dict) -> bool:
    name = str(job.get("name", ""))
    if not (name.startswith(JOB_PREFIX) or name == DEPS_JOB):
        return False
    if job.get("conclusion") != "cancelled":
        return False
    # GitHub reports runner_id 0 (or null) for a job that never got a runner.
    if job.get("runner_id") not in (None, 0):
        return False
    return not job.get("steps")


def is_capacity_cancel(job: dict, annotations: list[dict]) -> bool:
    return is_runner_less_cancel(job) and any(
        CAPACITY_MESSAGE in str(annotation.get("message", ""))
        for annotation in annotations
    )


def decide(
    jobs: list[dict],
    annotations_by_job: dict[str, list[dict]],
    run_attempt: int,
    max_attempts: int,
    event_head_sha: str,
    current_head_sha: str,
    pr_current: bool = True,
    newer_run: bool = False,
) -> dict:
    candidates = [
        job
        for job in jobs
        if is_capacity_cancel(job, annotations_by_job.get(str(job.get("id")), []))
    ]
    if not candidates:
        unmatched = [
            {
                "job_id": job["id"],
                "job_name": job["name"],
                "annotations": [
                    str(annotation.get("message", ""))
                    for annotation in annotations_by_job.get(str(job.get("id")), [])
                ],
            }
            for job in jobs
            if is_runner_less_cancel(job)
        ]
        return {"decision": "none", "job_ids": [], "job_names": [], "unmatched": unmatched}

    result = {
        "job_ids": [job["id"] for job in candidates],
        "job_names": [job["name"] for job in candidates],
        "run_attempt": run_attempt,
        "max_attempts": max_attempts,
    }
    # A pull request that moved on has its own newer run; never re-run old work.
    # A pull request that is closed, retargeted or no longer labelled macos-build is
    # not approved any more. A newer run on the same branch shares the PR concurrency
    # group, so re-running this one would cancel it.
    if current_head_sha and current_head_sha != event_head_sha:
        return {**result, "decision": "superseded"}
    if not pr_current or newer_run:
        return {**result, "decision": "superseded"}
    if run_attempt >= max_attempts:
        return {**result, "decision": "exhausted"}
    return {**result, "decision": "retry"}


def load_json(path: str):
    with open(path, encoding="utf-8") as handle:
        return json.load(handle)


def main(argv: list[str]) -> int:
    parser = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    commands = parser.add_subparsers(dest="command", required=True)
    decide_parser = commands.add_parser("decide")
    decide_parser.add_argument("--jobs", required=True)
    decide_parser.add_argument("--annotations", required=True)
    decide_parser.add_argument("--run-attempt", type=int, required=True)
    decide_parser.add_argument("--max-attempts", type=int, required=True)
    decide_parser.add_argument("--event-head-sha", required=True)
    decide_parser.add_argument("--current-head-sha", default="")
    decide_parser.add_argument("--pr-current", choices=("true", "false"), default="true")
    decide_parser.add_argument("--newer-run", choices=("true", "false"), default="false")
    args = parser.parse_args(argv)

    result = decide(
        load_json(args.jobs),
        load_json(args.annotations),
        args.run_attempt,
        args.max_attempts,
        args.event_head_sha,
        args.current_head_sha,
        pr_current=args.pr_current == "true",
        newer_run=args.newer_run == "true",
    )
    json.dump(result, sys.stdout, sort_keys=True)
    sys.stdout.write("\n")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
