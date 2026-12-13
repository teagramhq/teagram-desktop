#!/usr/bin/env python3
import json
import os
from pathlib import Path
import subprocess
import sys
import tempfile
import textwrap
import unittest
import zipfile
from contextlib import redirect_stderr, redirect_stdout
from io import BytesIO, StringIO
from unittest.mock import patch

try:
    import desktop_scale_check as scale_check
except ModuleNotFoundError:
    scale_check = None


REPORT = """DESKTOP_SCALE_REPORT_BEGIN
| Scenario | 1x | 100x | Ratio | Absolute budget | Noise band |
| --- | ---: | ---: | ---: | --- | --- |
| messages.getDialogs page (100 dialogs) | 10.00 ms | 12.00 ms | 1.20x | 50 ms | calibrating |
| contacts.getContacts full response | 10.00 ms | 12.00 ms | 1.20x | 50 ms | calibrating |
| contact change + name lookup | 10.00 ms | 12.00 ms | 1.20x | 50 ms | calibrating |
| cache read x100 | 10.00 ms | 12.00 ms | 1.20x | 50 ms | calibrating |
Directory enumerations per thumbnail cache access: 1x=0/100, 100x=0/100.
Main-thread steps over 50 ms: dialogs 1x=0, 100x=0; contacts.getContacts 1x=0, 100x=0; contact change and lookup 1x=0, 100x=0; thumbnail reads 1x=0, 100x=0; total=0.
Scenario checks: dialogs=1/1 state=1 contacts=1/1 contact change=1/1 cache=1/1.
Outcome: PASS
DESKTOP_SCALE_REPORT_END
"""

EXTENDED_REPORT = REPORT.replace(
    "| cache read x100 | 10.00 ms | 12.00 ms | 1.20x | 50 ms | calibrating |\n",
    "| cache read x100 | 10.00 ms | 12.00 ms | 1.20x | 50 ms | calibrating |\n"
    "| private history page (1M messages; 20 / 2,000 loaded) | 10.00 ms | "
    "12.00 ms | 1.20x | 50 ms | calibrating |\n"
    "| jump to date in 1M-message history | 10.00 ms | 12.00 ms | 1.20x | "
    "50 ms | calibrating |\n"
    "| group media page (200K messages; 20 / 2,000 loaded) | 10.00 ms | "
    "12.00 ms | 1.20x | 50 ms | calibrating |\n"
    "| messages.searchGlobal page (100 hits; 50 / 5,000 dialogs) | 10.00 ms | "
    "12.00 ms | 1.20x | 50 ms | calibrating |\n"
    "| updates.getDifference (1,000 messages; 50 / 5,000 dialogs) | 10.00 ms | "
    "12.00 ms | 1.20x | 50 ms | calibrating |\n",
).replace(
    "thumbnail reads 1x=0, 100x=0; total=0.",
    "thumbnail reads 1x=0, 100x=0; private history 1x=0, 100x=0; "
    "jump to date 1x=0, 100x=0; group media 1x=0, 100x=0; "
    "search 1x=0, 100x=0; update burst 1x=0, 100x=0; total=0.",
).replace(
    "Outcome: PASS",
    "Additional scenario checks: history=1/1 date=1/1 group=1/1 "
    "search=1/1 updates=1/1.\nOutcome: PASS",
)

COLD_CHAT_REPORT = EXTENDED_REPORT.replace(
    "| updates.getDifference (1,000 messages; 50 / 5,000 dialogs) | 10.00 ms | "
    "12.00 ms | 1.20x | 50 ms | calibrating |\n",
    "| updates.getDifference (1,000 messages; 50 / 5,000 dialogs) | 10.00 ms | "
    "12.00 ms | 1.20x | 50 ms | calibrating |\n"
    "| cold chat open (1 / 100 loaded messages) | 14.00 ms | 28.00 ms | "
    "2.00x | 50 ms | calibrating |\n",
).replace(
    "search=1/1 updates=1/1.\nOutcome: PASS",
    "search=1/1 updates=1/1.\n"
    "Cold chat open check: 2/2.\nOutcome: PASS",
).replace(
    "update burst 1x=0, 100x=0; total=0.",
    "update burst 1x=0, 100x=0; cold chat open 1x=0, 100x=0; total=0.",
)


def make_sample(one_ms=10.0, hundred_ms=12.0, stalls=0):
    scenarios = {}
    for name in scale_check.SCENARIOS:
        scenarios[name] = {
            "one_ms": one_ms,
            "hundred_ms": hundred_ms,
            "one_stalls": stalls,
            "hundred_stalls": stalls,
        }
    return {
        "schema_version": 3,
        "created_at": "2026-11-10T00:00:00Z",
        "valid": True,
        "scenario_checks_passed": True,
        "outcome": "PASS",
        "directory_enumerations": {"one": 0, "hundred": 0},
        "scenarios": scenarios,
    }


def make_schema_v2_sample(one_ms=10.0, hundred_ms=12.0, stalls=0):
    sample = make_sample(one_ms, hundred_ms, stalls)
    sample["schema_version"] = 2
    sample["scenarios"] = {
        name: sample["scenarios"][name]
        for name in scale_check.SCHEMA_V2_SCENARIOS
    }
    return sample


def make_runner_harness(root, history=None):
    repo_root = Path(__file__).parents[2]
    runner_temp = root / "runner-temp"
    runner_temp.mkdir()
    history_file = root / "history.json"
    history_file.write_text(json.dumps(history or []))

    bin_dir = root / "bin"
    bin_dir.mkdir()
    python_stub = bin_dir / "python3"
    python_stub.write_text(
        textwrap.dedent(
            """\
            #!/usr/bin/env bash
            set -euo pipefail

            if [[ "${1:-}" == ".github/scripts/desktop_scale_check.py" ]]; then
              case "${2:-}" in
                fetch)
                  printf 'fetch\\n' >> "$FETCH_CALL_LOG"
                  status="${MOCK_FETCH_STATUS:-0}"
                  if [[ "$status" != 0 ]]; then exit "$status"; fi
                  shift 2
                  output_path=
                  while (($#)); do
                    if [[ "$1" == --records-output ]]; then
                      output_path="$2"
                      shift 2
                    else
                      shift
                    fi
                  done
                  if [[ -f "$MOCK_HISTORY_FILE" ]]; then
                    cp "$MOCK_HISTORY_FILE" "$output_path"
                  else
                    printf '[]\\n' > "$output_path"
                  fi
                  printf 'record_count=%s\\nhistory_truncated=false\\n' "${MOCK_RECORD_COUNT:-0}"
                  printf 'history_malformed_count=0\\nhistory_first_error=\\n'
                  exit 0
                  ;;
                fetch-binary)
                  printf 'fetch-binary\\n' >> "$FETCH_CALL_LOG"
                  status="${MOCK_BINARY_STATUS:-0}"
                  if [[ "$status" != 0 ]]; then exit "$status"; fi
                  shift 2
                  binary_directory=
                  while (($#)); do
                    if [[ "$1" == --binary-directory ]]; then
                      binary_directory="$2"
                      shift 2
                    else
                      shift
                    fi
                  done
                  mkdir -p "$binary_directory"
                  printf 'dev binary' > "$binary_directory/Teagram"
                  exit 0
                  ;;
                evaluate)
                  printf 'evaluate %s\\n' "$*" >> "$EVALUATE_CALL_LOG"
                  status="${MOCK_EVALUATE_STATUS:-0}"
                  if [[ "$status" != 0 ]]; then exit "$status"; fi
                  ;;
              esac
            fi

            exec "$REAL_PYTHON3" "$@"
            """
        )
    )
    python_stub.chmod(0o755)

    docker_stub = bin_dir / "docker"
    docker_stub.write_text(
        textwrap.dedent(
            """\
            #!/usr/bin/env python3
            import os
            from pathlib import Path
            import sys
            import time

            count_path = Path(os.environ["DOCKER_COUNT_FILE"])
            count = int(count_path.read_text()) if count_path.exists() else 0
            count += 1
            count_path.write_text(str(count))
            binary = ""
            for index, value in enumerate(sys.argv):
                if value == "-e" and index + 1 < len(sys.argv):
                    if sys.argv[index + 1].startswith("DESKTOP_SCALE_BINARY="):
                        binary = sys.argv[index + 1].split("=", 1)[1]
            with Path(os.environ["DOCKER_CALL_LOG"]).open("a") as log:
                log.write(f"{count} {binary}\\n")
            sleep = float(os.environ.get("MOCK_DOCKER_SLEEP_SECONDS", "0"))
            if sleep:
                time.sleep(sleep)
            status = int(os.environ.get("MOCK_DOCKER_STATUS", "0"))
            fail_before_report = (
                os.environ.get("MOCK_DOCKER_FAIL_BEFORE_REPORT") == "true"
            )
            if status and fail_before_report:
                sys.exit(status)
            if os.environ.get("MOCK_DOCKER_NO_REPORT") == "true":
                sys.exit(status)
            slow_counts = set(os.environ.get("MOCK_DOCKER_SLOW_COUNTS", "").split(","))
            stall_counts = set(os.environ.get("MOCK_DOCKER_STALL_COUNTS", "").split(","))
            ratio_counts = {}
            for ratio_count in os.environ.get(
                "MOCK_DOCKER_RATIO_COUNTS", ""
            ).split(","):
                if ratio_count:
                    count_text, ratio_text = ratio_count.split("=", 1)
                    ratio_counts[count_text] = ratio_text
            outcome = os.environ.get("MOCK_DOCKER_OUTCOME", "PASS")
            one = "13.00" if str(count) in slow_counts else "10.00"
            hundred = ratio_counts.get(str(count), "12.00")
            dialogs_stalls = "1" if str(count) in stall_counts else "0"
            print(f\"\"\"DESKTOP_SCALE_REPORT_BEGIN
            | Scenario | 1x | 100x | Ratio | Absolute budget | Noise band |
            | --- | ---: | ---: | ---: | --- | --- |
            | messages.getDialogs page (100 dialogs) | {one} ms | {hundred} ms | 1.20x | 50 ms | calibrating |
            | contacts.getContacts full response | {one} ms | 12.00 ms | 1.20x | 50 ms | calibrating |
            | contact change + name lookup | {one} ms | {hundred} ms | 1.20x | 50 ms | calibrating |
            | cache read x100 | {one} ms | 12.00 ms | 1.20x | 50 ms | calibrating |
            | private history page (1M messages; 20 / 2,000 loaded) | {one} ms | 12.00 ms | 1.20x | 50 ms | calibrating |
            | jump to date in 1M-message history | {one} ms | 12.00 ms | 1.20x | 50 ms | calibrating |
            | group media page (200K messages; 20 / 2,000 loaded) | {one} ms | 12.00 ms | 1.20x | 50 ms | calibrating |
            | messages.searchGlobal page (100 hits; 50 / 5,000 dialogs) | {one} ms | 12.00 ms | 1.20x | 50 ms | calibrating |
            | updates.getDifference (1,000 messages; 50 / 5,000 dialogs) | {one} ms | {hundred} ms | 1.20x | 50 ms | calibrating |
            Directory enumerations per thumbnail cache access: 1x=0/100, 100x=0/100.
            Main-thread steps over 50 ms: dialogs 1x={dialogs_stalls}, 100x=0; contacts.getContacts 1x=0, 100x=0; contact change and lookup 1x=0, 100x=0; thumbnail reads 1x=0, 100x=0; private history 1x=0, 100x=0; jump to date 1x=0, 100x=0; group media 1x=0, 100x=0; search 1x=0, 100x=0; update burst 1x=0, 100x=0; total={dialogs_stalls}.
            Scenario checks: dialogs=1/1 state=1 contacts=1/1 contact change=1/1 cache=1/1.
            Additional scenario checks: history=1/1 date=1/1 group=1/1 search=1/1 updates=1/1.
            Outcome: {outcome}
            DESKTOP_SCALE_REPORT_END\"\"\")
            if status:
                sys.exit(status)
            """
        )
    )
    docker_stub.chmod(0o755)

    env = os.environ.copy()
    env.update(
        {
            "PATH": f"{bin_dir}:{env['PATH']}",
            "REAL_PYTHON3": sys.executable,
            "RUNNER_TEMP": str(runner_temp),
            "GITHUB_STEP_SUMMARY": str(root / "step-summary.md"),
            "GITHUB_OUTPUT": str(root / "github-output.txt"),
            "GITHUB_RUN_ID": "123",
            "GITHUB_RUN_ATTEMPT": "1",
            "GITHUB_SHA": "head-sha",
            "GITHUB_REF": "refs/pull/285/merge",
            "GITHUB_EVENT_NAME": "pull_request",
            "GITHUB_API_URL": "https://api.github.com",
            "GITHUB_REPOSITORY": "owner/repo",
            "GH_TOKEN": "token",
            "PR_BASE_SHA": "base-sha",
            "IMAGE_TAG": "tdesktop:test",
            "DESKTOP_SCALE_RUN_BUDGET_SECONDS": "270",
            "MOCK_RECORD_COUNT": str(len(history or [])),
            "MOCK_HISTORY_FILE": str(history_file),
            "MOCK_FETCH_STATUS": "0",
            "MOCK_BINARY_STATUS": "0",
            "MOCK_EVALUATE_STATUS": "0",
            "MOCK_DOCKER_STATUS": "0",
            "MOCK_DOCKER_OUTCOME": "PASS",
            "MOCK_DOCKER_FAIL_BEFORE_REPORT": "false",
            "MOCK_DOCKER_NO_REPORT": "false",
            "MOCK_DOCKER_SLEEP_SECONDS": "0",
            "MOCK_DOCKER_STALL_COUNTS": "",
            "MOCK_DOCKER_SLOW_COUNTS": "",
            "FETCH_CALL_LOG": str(root / "fetch-calls.txt"),
            "EVALUATE_CALL_LOG": str(root / "evaluate-calls.txt"),
            "DOCKER_COUNT_FILE": str(root / "docker-count.txt"),
            "DOCKER_CALL_LOG": str(root / "docker-calls.txt"),
        }
    )
    return repo_root, runner_temp, env


class DesktopScaleCheckTests(unittest.TestCase):
    def require_implementation(self):
        self.assertIsNotNone(
            scale_check,
            "desktop_scale_check.py must implement recorded-run evaluation",
        )

    def test_parses_per_scenario_timings_and_absolute_stalls(self):
        self.require_implementation()
        sample = scale_check.parse_report(REPORT)
        row = sample["scenarios"]["cache read x100"]
        self.assertEqual(row["one_ms"], 10.0)
        self.assertEqual(row["hundred_ms"], 12.0)
        self.assertEqual(row["one_stalls"], 0)
        self.assertEqual(sample["directory_enumerations"], {"one": 0, "hundred": 0})
        self.assertTrue(sample["valid"])

    def test_cold_chat_open_scenario_is_parsed_and_stalls_fail_the_gate(self):
        self.require_implementation()
        sample = scale_check.parse_report(COLD_CHAT_REPORT)
        scenario = "cold chat open (1 / 100 loaded messages)"
        self.assertEqual(sample["schema_version"], 3)
        self.assertEqual(sample["scenarios"][scenario]["one_ms"], 14.0)
        self.assertEqual(sample["scenarios"][scenario]["hundred_ms"], 28.0)
        self.assertTrue(sample["valid"])
        incomplete = scale_check.parse_report(
            COLD_CHAT_REPORT.replace(
                "Cold chat open check: 2/2.", "Cold chat open check: 1/2."
            )
        )
        self.assertFalse(incomplete["scenario_checks_passed"])
        self.assertFalse(incomplete["valid"])

        records = [make_sample() for _ in range(scale_check.MIN_DEV_RUNS)]
        for record in records:
            record["scenarios"][scenario]["one_stalls"] = 1
        base = [make_sample(), make_sample()]
        head = [make_sample(), make_sample()]
        for head_sample in head:
            head_sample["scenarios"][scenario]["one_stalls"] = 1

        result = scale_check.evaluate(records, base, head)

        self.assertNotIn(scenario, result["exceptions"])
        self.assertTrue(
            any(
                scenario in failure and "exceeded 50 ms" in failure
                for failure in result["failures"]
            )
        )

    def test_failed_dialog_state_check_fails_the_scale_step(self):
        self.require_implementation()
        with tempfile.TemporaryDirectory() as directory:
            report = Path(directory) / "report.txt"
            sample = Path(directory) / "sample.json"
            report.write_text(REPORT.replace("state=1", "state=0"))
            result = subprocess.run(
                [
                    sys.executable,
                    str(Path(__file__).with_name("desktop_scale_check.py")),
                    "parse",
                    "--report",
                    str(report),
                    "--output",
                    str(sample),
                ],
                capture_output=True,
                text=True,
                check=False,
            )
            parsed = json.loads(sample.read_text())

        self.assertEqual(result.returncode, 3)
        self.assertFalse(parsed["scenario_checks_passed"])
        self.assertFalse(parsed["valid"])

    def test_summary_includes_additional_scenario_timings_and_bands(self):
        self.require_implementation()
        sample = scale_check.parse_report(EXTENDED_REPORT)
        sample["created_at"] = "2026-11-10T00:00:00Z"
        history = []
        for index in range(scale_check.MIN_DEV_RUNS):
            record = dict(sample)
            record["created_at"] = f"2026-11-{index + 1:02d}T00:00:00Z"
            history.append(record)

        result = scale_check.evaluate(history, [sample, sample], [sample, sample])
        summary = scale_check.format_summary(result, sample)
        expected_scenarios = [
            "private history page (1M messages; 20 / 2,000 loaded)",
            "jump to date in 1M-message history",
            "group media page (200K messages; 20 / 2,000 loaded)",
            "messages.searchGlobal page (100 hits; 50 / 5,000 dialogs)",
            "updates.getDifference (1,000 messages; 50 / 5,000 dialogs)",
        ]

        for scenario in expected_scenarios:
            with self.subTest(scenario=scenario):
                budget = "50 ms main-thread step"
                self.assertIn(
                    f"| {scenario} | 10.00 ms → 10.00 ms | "
                    f"12.00 ms → 12.00 ms | "
                    f"1.20x (n=2; range 1.20–1.20x) | {budget} | "
                    "1x ±3σ 0.00 ms; 100x ±3σ 0.00 ms |",
                    summary,
                )

    def test_accepts_schema_v2_baselines_and_rejects_cold_chat(self):
        self.require_implementation()
        parsed = scale_check.parse_report(EXTENDED_REPORT)
        self.assertEqual(parsed["schema_version"], 2)

        sample = make_schema_v2_sample()
        self.assertEqual(
            set(sample["scenarios"]), set(scale_check.SCHEMA_V2_SCENARIOS)
        )
        self.assertTrue(scale_check._is_valid_record(sample))

        with_cold_chat = dict(sample)
        with_cold_chat["scenarios"] = dict(sample["scenarios"])
        with_cold_chat["scenarios"][scale_check.COLD_CHAT_OPEN_SCENARIO] = (
            make_sample()["scenarios"][scale_check.COLD_CHAT_OPEN_SCENARIO]
        )
        self.assertFalse(scale_check._is_valid_record(with_cold_chat))

        history = []
        for index in range(scale_check.MIN_DEV_RUNS):
            record = make_schema_v2_sample()
            record["created_at"] = f"2026-11-{index + 1:02d}T00:00:00Z"
            history.append(record)
        result = scale_check.evaluate(
            history,
            [sample, sample],
            [sample, sample],
            report_only=True,
        )
        self.assertEqual(result["record_count"], scale_check.MIN_DEV_RUNS)
        self.assertEqual(
            result["scenario_counts"][scale_check.COLD_CHAT_OPEN_SCENARIO], 0
        )

    def test_accepts_legacy_dev_report_without_additional_scenarios(self):
        self.require_implementation()
        sample = scale_check.parse_report(REPORT)
        sample["created_at"] = "2026-11-10T00:00:00Z"

        self.assertTrue(sample["valid"])
        self.assertEqual(sample["schema_version"], 1)
        self.assertTrue(scale_check._is_valid_record(sample))
        self.assertEqual(
            set(sample["scenarios"]),
            {
                "messages.getDialogs page (100 dialogs)",
                "contacts.getContacts full response",
                "contact change + name lookup",
                "cache read x100",
            },
        )

        head = scale_check.parse_report(EXTENDED_REPORT)
        head["created_at"] = "2026-11-11T00:00:00Z"
        history = []
        for index in range(scale_check.MIN_DEV_RUNS):
            record = dict(sample)
            record["created_at"] = f"2026-11-{index + 1:02d}T00:00:00Z"
            history.append(record)
        result = scale_check.evaluate(history, [sample, sample], [head, head])
        summary = scale_check.format_summary(result, head)

        self.assertIn(
            "| private history page (1M messages; 20 / 2,000 loaded) | "
            "n/a → 10.00 ms | n/a → 12.00 ms | "
            "1.20x (n=2; range 1.20–1.20x) | "
            "50 ms main-thread step | calibrating: 0/20 |",
            summary,
        )

    def test_main_thread_stalls_remain_valid_timing_samples(self):
        self.require_implementation()
        report = REPORT.replace("dialogs 1x=0, 100x=0", "dialogs 1x=1, 100x=0")
        report = report.replace("thumbnail reads 1x=0, 100x=0; total=0", "thumbnail reads 1x=0, 100x=0; total=1")

        sample = scale_check.parse_report(report)

        self.assertTrue(sample["valid"])
        self.assertEqual(
            sample["scenarios"]["messages.getDialogs page (100 dialogs)"]["one_stalls"],
            1,
        )

    def test_invalid_app_report_is_saved_but_fails_the_scale_step(self):
        self.require_implementation()
        with tempfile.TemporaryDirectory() as directory:
            report = Path(directory) / "report.txt"
            sample = Path(directory) / "sample.json"
            report.write_text(REPORT.replace("Outcome: PASS", "Outcome: FAIL"))
            result = subprocess.run(
                [
                    sys.executable,
                    str(Path(__file__).with_name("desktop_scale_check.py")),
                    "parse",
                    "--report",
                    str(report),
                    "--output",
                    str(sample),
                ],
                capture_output=True,
                text=True,
                check=False,
            )
            self.assertEqual(result.returncode, 3)
            self.assertFalse(json.loads(sample.read_text())["valid"])

    def test_uses_latest_twenty_dev_runs_for_noise(self):
        self.require_implementation()
        records = [make_sample() for _ in range(25)]
        for index, record in enumerate(records):
            record["created_at"] = f"2026-11-{index + 1:02d}T00:00:00Z"
            record["scenarios"]["cache read x100"]["one_ms"] = (
                100.0 if index < 5 else 10.0
            )
        selected = scale_check.latest_records(records, 20)
        self.assertEqual(len(selected), 20)
        self.assertEqual(selected[0]["scenarios"]["cache read x100"]["one_ms"], 10.0)
        self.assertEqual(selected[-1]["scenarios"]["cache read x100"]["one_ms"], 10.0)
        result = scale_check.evaluate(
            records, [make_sample()], [make_sample()], report_only=True
        )
        self.assertEqual(result["rows"]["cache read x100"]["noise_one_ms"], 0.0)

    def test_fetches_latest_twenty_dev_samples_and_matching_base_binary(self):
        self.require_implementation()
        samples = []
        artifacts = []
        archives = {}
        for index in range(21):
            sample = make_sample()
            sample["created_at"] = f"2026-11-{index + 1:02d}T00:00:00Z"
            sample["scenarios"]["cache read x100"]["one_ms"] = float(index + 1)
            sample["run_id"] = str(index + 1)
            samples.append(sample)
            artifact_id = index + 1
            artifacts.append(
                {
                    "id": artifact_id,
                    "expired": False,
                    "created_at": sample["created_at"],
                    "workflow_run": {"head_branch": "dev"},
                }
            )
            archive = BytesIO()
            with zipfile.ZipFile(archive, "w") as bundle:
                bundle.writestr(
                    "desktop-scale-sample.json", json.dumps(sample).encode()
                )
            archives[artifact_id] = archive.getvalue()

        for artifact_id, created_at, expired, branch in (
            (22, "2026-11-22T00:00:00Z", True, "dev"),
            (23, "2026-11-23T00:00:00Z", False, "feature/scale"),
        ):
            sample = make_sample(one_ms=100.0)
            sample["created_at"] = created_at
            archive = BytesIO()
            with zipfile.ZipFile(archive, "w") as bundle:
                bundle.writestr(
                    "desktop-scale-sample.json", json.dumps(sample).encode()
                )
            archives[artifact_id] = archive.getvalue()
            artifacts.append(
                {
                    "id": artifact_id,
                    "expired": expired,
                    "created_at": created_at,
                    "workflow_run": {"head_branch": branch},
                }
            )

        binary_archive = BytesIO()
        with zipfile.ZipFile(binary_archive, "w") as bundle:
            bundle.writestr("Teagram", b"dev app")
        archives[100] = binary_archive.getvalue()
        def list_artifacts(_api_url, _token, _repository, name):
            if name == "desktop-scale-dev":
                return artifacts
            self.fail(f"base binary must use the run-scoped API, got {name}")

        def api_json(_api_url, _token, endpoint, query=None):
            if endpoint == "/repos/owner/repo/actions/runs":
                self.assertEqual(
                    query,
                    {
                        "head_sha": "base-sha",
                        "branch": "dev",
                        "per_page": 100,
                        "page": 1,
                    },
                )
                return {
                    "workflow_runs": [
                        {
                            "id": 456,
                            "head_sha": "base-sha",
                            "head_branch": "dev",
                            "path": ".github/workflows/linux.yml",
                            "status": "completed",
                            "conclusion": "success",
                            "created_at": "2026-11-22T00:00:00Z",
                        }
                    ]
                }
            self.assertEqual(endpoint, "/repos/owner/repo/actions/runs/456/artifacts")
            return {
                "artifacts": [
                    {"id": 100, "name": "Teagram", "expired": False}
                ]
            }

        with tempfile.TemporaryDirectory() as directory:
            records_path = Path(directory) / "history.json"
            binary_dir = Path(directory) / "base"
            with patch.object(
                scale_check, "_artifact_pages", side_effect=list_artifacts
            ), patch.object(
                scale_check, "_api_json", side_effect=api_json
            ), patch.object(
                scale_check,
                "_download_artifact",
                side_effect=lambda _api, _token, _repo, artifact_id, **_kwargs: archives[
                    artifact_id
                ],
            ):
                (
                    records,
                    binary_found,
                    history_truncated,
                    _malformed_count,
                    _first_error,
                ) = scale_check.fetch_baseline(
                    "https://api.github.com",
                    "token",
                    "owner/repo",
                    "base-sha",
                    records_path,
                    binary_dir,
                    require_binary=True,
                )
            self.assertEqual(len(records), 20)
            self.assertEqual(
                records[0]["scenarios"]["cache read x100"]["one_ms"], 2.0
            )
            self.assertTrue(binary_found)
            self.assertFalse(history_truncated)
            self.assertEqual((binary_dir / "Teagram").read_bytes(), b"dev app")
            self.assertTrue(binary_dir.joinpath("Teagram").stat().st_mode & 0o111)

    def test_base_binary_lookup_uses_only_the_matching_dev_run(self):
        self.require_implementation()
        archive = BytesIO()
        with zipfile.ZipFile(archive, "w") as bundle:
            bundle.writestr("Teagram", b"matching base binary")
        api_calls = []

        def api_json(_api, _token, endpoint, query=None):
            api_calls.append((endpoint, query))
            if endpoint.endswith("/actions/runs"):
                return {
                    "workflow_runs": [
                        {
                            "id": 455,
                            "head_sha": "base-sha",
                            "head_branch": "dev",
                            "path": ".github/workflows/pr_cache_cleanup.yml",
                            "status": "completed",
                            "conclusion": "success",
                            "created_at": "2026-11-23T00:00:00Z",
                        },
                        {
                            "id": 456,
                            "head_sha": "base-sha",
                            "head_branch": "dev",
                            "path": ".github/workflows/linux.yml",
                            "status": "completed",
                            "conclusion": "success",
                            "created_at": "2026-11-22T00:00:00Z",
                        },
                    ]
                }
            self.assertTrue(endpoint.endswith("/actions/runs/456/artifacts"))
            return {
                "artifacts": [
                    {"id": 900, "name": "Teagram", "expired": True},
                    {"id": 901, "name": "Other", "expired": False},
                    {"id": 902, "name": "Teagram", "expired": False},
                ]
            }

        with tempfile.TemporaryDirectory() as directory:
            with patch.object(
                scale_check, "_api_json", side_effect=api_json
            ), patch.object(
                scale_check,
                "_download_artifact",
                return_value=archive.getvalue(),
            ) as download:
                found = scale_check.fetch_base_binary(
                    "https://api.github.com",
                    "token",
                    "owner/repo",
                    "base-sha",
                    directory,
                )

            self.assertTrue(found)
            self.assertEqual(
                (Path(directory) / "Teagram").read_bytes(), b"matching base binary"
            )

        self.assertEqual(
            api_calls[0],
            (
                "/repos/owner/repo/actions/runs",
                {
                    "head_sha": "base-sha",
                    "branch": "dev",
                    "per_page": 100,
                    "page": 1,
                },
            ),
        )
        self.assertEqual(
            api_calls[1][0], "/repos/owner/repo/actions/runs/456/artifacts"
        )
        self.assertEqual(download.call_args.args[3], 902)

    def base_lookup_api(self, commits, linux_run_shas, compares=None):
        api_calls = []
        compares = compares or {}

        def api_json(_api, _token, endpoint, query=None):
            api_calls.append(endpoint)
            if "/compare/" in endpoint:
                return compares[endpoint.rsplit("...", 1)[1]]
            if endpoint.endswith("/actions/runs"):
                sha = query["head_sha"]
                if sha not in linux_run_shas:
                    return {"workflow_runs": []}
                return {
                    "workflow_runs": [
                        {
                            "id": 500,
                            "head_sha": sha,
                            "head_branch": "dev",
                            "path": ".github/workflows/linux.yml",
                            "status": "completed",
                            "conclusion": "success",
                            "created_at": "2026-12-11T00:00:00Z",
                        }
                    ]
                }
            if "/commits/" in endpoint:
                return commits[endpoint.rsplit("/", 1)[1]]
            return {
                "artifacts": [
                    {"id": 700, "name": "Teagram", "expired": False},
                ]
            }

        return api_json, api_calls

    def test_push_filter_mirrors_linux_yml_push_paths(self):
        self.require_implementation()
        workflow = (
            Path(__file__).resolve().parents[2] / ".github/workflows/linux.yml"
        ).read_text()
        push_block = workflow.split("\n  push:\n", 1)[1].split("\n  schedule:\n", 1)[0]
        parsed = []
        for line in push_block.splitlines():
            stripped = line.strip()
            if stripped.startswith("- '") and stripped.endswith("'"):
                body = stripped[3:-1]
                negated = body.startswith("!")
                parsed.append((body[1:] if negated else body, not negated))
        self.assertEqual(tuple(parsed), scale_check.LINUX_PUSH_PATH_FILTER)

        self.assertTrue(
            scale_check._dev_push_builds_linux(".github/scripts/desktop_scale_check.py")
        )
        self.assertFalse(scale_check._dev_push_builds_linux(".github/workflows/macos.yml"))
        self.assertFalse(scale_check._dev_push_builds_linux("docs/notes.md"))
        self.assertFalse(scale_check._dev_push_builds_linux("README.md"))
        self.assertFalse(scale_check._dev_push_builds_linux("snap/teagram.yaml"))
        self.assertTrue(scale_check._dev_push_builds_linux("Telegram/SourceFiles/core.cpp"))

    def test_base_with_its_own_dev_artifact_does_not_walk_history(self):
        self.require_implementation()
        archive = BytesIO()
        with zipfile.ZipFile(archive, "w") as bundle:
            bundle.writestr("Teagram", b"base binary")
        api_json, api_calls = self.base_lookup_api({}, {"base-sha"})

        with tempfile.TemporaryDirectory() as directory, patch.object(
            scale_check, "_api_json", side_effect=api_json
        ), patch.object(
            scale_check, "_download_artifact", return_value=archive.getvalue()
        ):
            found = scale_check.fetch_base_binary(
                "https://api.github.com", "token", "owner/repo", "base-sha", directory
            )
            self.assertTrue(found)
            self.assertEqual((Path(directory) / "Teagram").read_bytes(), b"base binary")

        self.assertFalse(any("/commits/" in endpoint for endpoint in api_calls))

    def test_base_outside_linux_build_uses_nearest_ancestor_binary(self):
        self.require_implementation()
        archive = BytesIO()
        with zipfile.ZipFile(archive, "w") as bundle:
            bundle.writestr("Teagram", b"ancestor binary")
        commits = {
            "base-sha": {
                "parents": [{"sha": "parent-sha"}],
                "files": [
                    {"filename": ".github/workflows/macos.yml"},
                    {"filename": "docs/notes.md"},
                ],
            }
        }
        api_json, api_calls = self.base_lookup_api(commits, {"parent-sha"})
        stdout = StringIO()

        with tempfile.TemporaryDirectory() as directory, patch.object(
            scale_check, "_api_json", side_effect=api_json
        ), patch.object(
            scale_check, "_download_artifact", return_value=archive.getvalue()
        ), redirect_stdout(stdout):
            found = scale_check.fetch_base_binary(
                "https://api.github.com", "token", "owner/repo", "base-sha", directory
            )
            self.assertTrue(found)
            self.assertEqual(
                (Path(directory) / "Teagram").read_bytes(), b"ancestor binary"
            )

        self.assertIn("parent-sha", stdout.getvalue())
        self.assertIn("base-sha", stdout.getvalue())
        self.assertIn("/repos/owner/repo/actions/runs/500/artifacts", api_calls)

    def test_base_with_product_change_before_ancestor_build_fails(self):
        self.require_implementation()
        commits = {
            "base-sha": {
                "parents": [{"sha": "parent-sha"}],
                "files": [{"filename": "Telegram/SourceFiles/core.cpp"}],
            }
        }
        api_json, api_calls = self.base_lookup_api(commits, {"parent-sha"})

        with tempfile.TemporaryDirectory() as directory, patch.object(
            scale_check, "_api_json", side_effect=api_json
        ), patch.object(scale_check, "_download_artifact"):
            with self.assertRaisesRegex(
                scale_check.ScaleCheckError,
                "PR base SHA base-sha.*Telegram/SourceFiles/core.cpp",
            ):
                scale_check.fetch_base_binary(
                    "https://api.github.com", "token", "owner/repo", "base-sha", directory
                )

        self.assertFalse(any(endpoint.endswith("/commits/parent-sha") for endpoint in api_calls))

    def test_base_rename_out_of_a_product_path_still_fails(self):
        self.require_implementation()
        commits = {
            "base-sha": {
                "parents": [{"sha": "parent-sha"}],
                "files": [
                    {
                        "filename": "docs/core.cpp",
                        "previous_filename": "Telegram/SourceFiles/core.cpp",
                    }
                ],
            }
        }
        api_json, _calls = self.base_lookup_api(commits, {"parent-sha"})

        with tempfile.TemporaryDirectory() as directory, patch.object(
            scale_check, "_api_json", side_effect=api_json
        ), patch.object(scale_check, "_download_artifact"):
            with self.assertRaisesRegex(
                scale_check.ScaleCheckError,
                "PR base SHA base-sha.*Telegram/SourceFiles/core.cpp",
            ):
                scale_check.fetch_base_binary(
                    "https://api.github.com", "token", "owner/repo", "base-sha", directory
                )

    def test_base_commit_with_truncated_file_list_cannot_be_skipped(self):
        self.require_implementation()
        files = [
            {"filename": f".github/workflows/file-{index}.yml"} for index in range(300)
        ]
        commits = {"base-sha": {"parents": [{"sha": "parent-sha"}], "files": files}}
        api_json, _calls = self.base_lookup_api(commits, {"parent-sha"})

        with tempfile.TemporaryDirectory() as directory, patch.object(
            scale_check, "_api_json", side_effect=api_json
        ), patch.object(scale_check, "_download_artifact"):
            with self.assertRaisesRegex(
                scale_check.ScaleCheckError,
                "PR base SHA base-sha.*cannot be checked",
            ):
                scale_check.fetch_base_binary(
                    "https://api.github.com", "token", "owner/repo", "base-sha", directory
                )

    def test_product_commit_between_base_and_artifact_fails_naming_it(self):
        self.require_implementation()
        commits = {
            "base-sha": {
                "parents": [{"sha": "middle-sha"}],
                "files": [{"filename": "docs/notes.md"}],
            },
            "middle-sha": {
                "parents": [{"sha": "artifact-sha"}],
                "files": [{"filename": "Telegram/SourceFiles/core.cpp"}],
            },
        }
        api_json, _calls = self.base_lookup_api(commits, {"artifact-sha"})

        with tempfile.TemporaryDirectory() as directory, patch.object(
            scale_check, "_api_json", side_effect=api_json
        ), patch.object(scale_check, "_download_artifact"):
            with self.assertRaisesRegex(
                scale_check.ScaleCheckError,
                "PR base SHA base-sha.*middle-sha.*Telegram/SourceFiles/core.cpp",
            ):
                scale_check.fetch_base_binary(
                    "https://api.github.com", "token", "owner/repo", "base-sha", directory
                )

    def base_lookup_api_with_running_base(self, commits):
        running = {
            "id": 501,
            "head_sha": "base-sha",
            "head_branch": "dev",
            "path": ".github/workflows/linux.yml",
            "status": "in_progress",
            "conclusion": None,
            "created_at": "2026-12-11T00:00:00Z",
        }
        lookup, _calls = self.base_lookup_api(commits, {"parent-sha"})

        def api_json(api, token, endpoint, query=None):
            if endpoint.endswith("/actions/runs") and query["head_sha"] == "base-sha":
                return {"workflow_runs": [running]}
            if endpoint.endswith("/actions/runs/501/artifacts"):
                return {"artifacts": []}
            return lookup(api, token, endpoint, query)

        return api_json

    def test_base_run_still_running_is_named_in_the_error_and_the_notice(self):
        self.require_implementation()
        product = {
            "base-sha": {
                "parents": [{"sha": "parent-sha"}],
                "files": [{"filename": "Telegram/SourceFiles/core.cpp"}],
            }
        }
        with tempfile.TemporaryDirectory() as directory, patch.object(
            scale_check,
            "_api_json",
            side_effect=self.base_lookup_api_with_running_base(product),
        ), patch.object(scale_check, "_download_artifact"):
            with self.assertRaisesRegex(
                scale_check.ScaleCheckError,
                "base-sha has dev Linux run 501 still in_progress, "
                "so rerun after it completes",
            ):
                scale_check.fetch_base_binary(
                    "https://api.github.com", "token", "owner/repo", "base-sha", directory
                )

        archive = BytesIO()
        with zipfile.ZipFile(archive, "w") as bundle:
            bundle.writestr("Teagram", b"ancestor binary")
        docs = {
            "base-sha": {
                "parents": [{"sha": "parent-sha"}],
                "files": [{"filename": "docs/notes.md"}],
            }
        }
        stdout = StringIO()
        with tempfile.TemporaryDirectory() as directory, patch.object(
            scale_check,
            "_api_json",
            side_effect=self.base_lookup_api_with_running_base(docs),
        ), patch.object(
            scale_check, "_download_artifact", return_value=archive.getvalue()
        ), redirect_stdout(stdout):
            found = scale_check.fetch_base_binary(
                "https://api.github.com", "token", "owner/repo", "base-sha", directory
            )
            self.assertTrue(found)

        self.assertIn(
            "PR base base-sha has dev Linux run 501 still in_progress, "
            "so rerun after it completes and its changes",
            stdout.getvalue(),
        )
        self.assertIn("parent-sha", stdout.getvalue())

    def merge_base_commit(self):
        return {
            "parents": [{"sha": "parent-sha"}, {"sha": "side-sha"}],
            "files": [],
        }

    def test_docs_only_merge_falls_back_to_its_first_parent_binary(self):
        self.require_implementation()
        archive = BytesIO()
        with zipfile.ZipFile(archive, "w") as bundle:
            bundle.writestr("Teagram", b"first parent binary")
        commits = {"base-sha": self.merge_base_commit()}
        compares = {"base-sha": {"files": [{"filename": "docs/notes.md"}]}}
        api_json, api_calls = self.base_lookup_api(
            commits, {"parent-sha"}, compares
        )
        stdout = StringIO()

        with tempfile.TemporaryDirectory() as directory, patch.object(
            scale_check, "_api_json", side_effect=api_json
        ), patch.object(
            scale_check, "_download_artifact", return_value=archive.getvalue()
        ), redirect_stdout(stdout):
            found = scale_check.fetch_base_binary(
                "https://api.github.com", "token", "owner/repo", "base-sha", directory
            )
            self.assertTrue(found)
            self.assertEqual(
                (Path(directory) / "Teagram").read_bytes(), b"first parent binary"
            )

        self.assertIn("parent-sha", stdout.getvalue())
        self.assertIn(
            "/repos/owner/repo/compare/parent-sha...base-sha", api_calls
        )

    def test_merge_with_product_change_against_first_parent_fails(self):
        self.require_implementation()
        commits = {"base-sha": self.merge_base_commit()}
        compares = {
            "base-sha": {"files": [{"filename": "Telegram/SourceFiles/core.cpp"}]}
        }
        api_json, _calls = self.base_lookup_api(commits, {"parent-sha"}, compares)

        with tempfile.TemporaryDirectory() as directory, patch.object(
            scale_check, "_api_json", side_effect=api_json
        ), patch.object(scale_check, "_download_artifact"):
            with self.assertRaisesRegex(
                scale_check.ScaleCheckError,
                "PR base SHA base-sha.*Telegram/SourceFiles/core.cpp",
            ):
                scale_check.fetch_base_binary(
                    "https://api.github.com", "token", "owner/repo", "base-sha", directory
                )

    def test_merge_with_truncated_first_parent_diff_cannot_be_checked(self):
        self.require_implementation()
        commits = {"base-sha": self.merge_base_commit()}
        compares = {
            "base-sha": {
                "files": [
                    {"filename": f"docs/note-{index}.md"} for index in range(300)
                ]
            }
        }
        api_json, _calls = self.base_lookup_api(commits, {"parent-sha"}, compares)

        with tempfile.TemporaryDirectory() as directory, patch.object(
            scale_check, "_api_json", side_effect=api_json
        ), patch.object(scale_check, "_download_artifact"):
            with self.assertRaisesRegex(
                scale_check.ScaleCheckError,
                "PR base SHA base-sha.*cannot be checked",
            ):
                scale_check.fetch_base_binary(
                    "https://api.github.com", "token", "owner/repo", "base-sha", directory
                )

    def test_base_walk_passes_a_long_run_of_skipped_commits(self):
        self.require_implementation()
        archive = BytesIO()
        with zipfile.ZipFile(archive, "w") as bundle:
            bundle.writestr("Teagram", b"old binary")
        commits = {}
        for index in range(8):
            commits[f"c{index}"] = {
                "parents": [{"sha": f"c{index + 1}"}],
                "files": [{"filename": ".github/workflows/macos.yml"}],
            }
        api_json, api_calls = self.base_lookup_api(commits, {"c8"})
        stdout = StringIO()
        with tempfile.TemporaryDirectory() as directory, patch.object(
            scale_check, "_api_json", side_effect=api_json
        ), patch.object(
            scale_check, "_download_artifact", return_value=archive.getvalue()
        ), redirect_stdout(stdout):
            found = scale_check.fetch_base_binary(
                "https://api.github.com", "token", "owner/repo", "c0", directory
            )
            self.assertTrue(found)
            self.assertEqual((Path(directory) / "Teagram").read_bytes(), b"old binary")

        self.assertIn("c8", stdout.getvalue())
        run_lookups = [call for call in api_calls if call.endswith("/actions/runs")]
        self.assertEqual(len(run_lookups), 9)

    def test_base_walk_stops_when_its_time_budget_is_spent(self):
        self.require_implementation()
        commits = {
            "c0": {
                "parents": [{"sha": "c1"}],
                "files": [{"filename": ".github/workflows/macos.yml"}],
            }
        }
        api_json, _calls = self.base_lookup_api(commits, set())
        with tempfile.TemporaryDirectory() as directory, patch.object(
            scale_check, "_api_json", side_effect=api_json
        ), patch.object(scale_check, "BASE_WALK_SECONDS", 0):
            with self.assertRaisesRegex(
                scale_check.ScaleCheckError, "ran out of its 0-second budget at c0"
            ):
                scale_check.fetch_base_binary(
                    "https://api.github.com", "token", "owner/repo", "c0", directory
                )

    def test_history_only_fetch_cli_does_not_request_a_base_binary(self):
        self.require_implementation()
        sample = make_sample()
        sample["created_at"] = "2026-11-10T00:00:00Z"
        archive_bytes = BytesIO()
        with zipfile.ZipFile(archive_bytes, "w") as bundle:
            bundle.writestr(scale_check.SAMPLE_FILE_NAME, json.dumps(sample).encode())
        artifacts = [
            {
                "id": 1,
                "expired": False,
                "created_at": sample["created_at"],
                "workflow_run": {"head_branch": "dev"},
            }
        ]

        with tempfile.TemporaryDirectory() as directory:
            records_path = Path(directory) / "history.json"
            stdout = StringIO()
            with patch.object(
                scale_check,
                "_artifact_pages",
                return_value=artifacts,
            ) as list_artifacts, patch.object(
                scale_check, "_download_artifact", return_value=archive_bytes.getvalue()
            ), redirect_stdout(stdout):
                status = scale_check.main(
                    [
                        "fetch",
                        "--history-only",
                        "--api-url",
                        "https://api.github.com",
                        "--token",
                        "token",
                        "--repository",
                        "owner/repo",
                        "--records-output",
                        str(records_path),
                    ]
                )

            self.assertEqual(json.loads(records_path.read_text()), [sample])

        self.assertEqual(status, 0)
        self.assertIn("record_count=1", stdout.getvalue())
        self.assertIn("binary_available=false", stdout.getvalue())
        self.assertEqual(
            list_artifacts.call_args.args[-1], scale_check.DEV_ARTIFACT_NAME
        )

    def test_malformed_dev_samples_are_skipped_and_reported(self):
        self.require_implementation()
        artifacts = []
        archives = {}
        for index in range(22):
            artifact_id = index + 1
            sample = make_sample()
            sample["created_at"] = f"2026-11-{index + 1:02d}T00:00:00Z"
            if index == 20:
                sample["scenarios"] = None
            artifacts.append(
                {
                    "id": artifact_id,
                    "expired": False,
                    "created_at": sample["created_at"],
                    "workflow_run": {"head_branch": "dev"},
                }
            )
            archive = BytesIO()
            with zipfile.ZipFile(archive, "w") as bundle:
                payload = b"not-json" if index == 21 else json.dumps(sample).encode()
                bundle.writestr(scale_check.SAMPLE_FILE_NAME, payload)
            archives[artifact_id] = archive.getvalue()

        stdout = StringIO()
        with tempfile.TemporaryDirectory() as directory:
            with patch.object(
                scale_check, "_artifact_pages", return_value=artifacts
            ), patch.object(
                scale_check,
                "_download_artifact",
                side_effect=lambda _api, _token, _repo, artifact_id, **_kwargs: (
                    archives[artifact_id]
                ),
            ), redirect_stdout(stdout):
                status = scale_check.main(
                    [
                        "fetch",
                        "--history-only",
                        "--api-url",
                        "https://api.github.com",
                        "--token",
                        "token",
                        "--repository",
                        "owner/repo",
                        "--records-output",
                        str(Path(directory) / "history.json"),
                    ]
                )

            saved = json.loads((Path(directory) / "history.json").read_text())

        self.assertEqual(status, 0)
        self.assertEqual(len(saved), 20)
        self.assertIn("history_malformed_count=2", stdout.getvalue())
        self.assertIn("history_first_error=artifact 22:", stdout.getvalue())
        first_error = next(
            line.split("=", 1)[1]
            for line in stdout.getvalue().splitlines()
            if line.startswith("history_first_error=")
        )
        result = scale_check.evaluate(
            saved,
            [],
            [make_sample()],
            report_only=True,
            history_malformed_count=2,
            history_first_error=first_error,
        )
        summary = scale_check.format_summary(result, make_sample())
        self.assertIn("Skipped 2 malformed dev scale artifact record(s)", summary)
        self.assertIn(first_error, summary)

    def test_history_artifact_read_retries_once_then_accepts_sample(self):
        self.require_implementation()
        sample = make_sample()
        sample["created_at"] = "2026-11-10T00:00:00Z"
        artifact = {
            "id": 1,
            "expired": False,
            "created_at": sample["created_at"],
            "workflow_run": {"head_branch": "dev"},
        }
        archive = BytesIO()
        with zipfile.ZipFile(archive, "w") as bundle:
            bundle.writestr(scale_check.SAMPLE_FILE_NAME, json.dumps(sample).encode())

        with tempfile.TemporaryDirectory() as directory:
            with patch.object(
                scale_check, "_artifact_pages", return_value=[artifact]
            ), patch.object(
                scale_check,
                "_download_artifact",
                side_effect=[OSError("transient read"), archive.getvalue()],
            ) as download:
                (
                    records,
                    truncated,
                    malformed_count,
                    first_error,
                ) = scale_check.fetch_history(
                    "https://api.github.com",
                    "token",
                    "owner/repo",
                    Path(directory) / "history.json",
                )

        self.assertEqual(len(records), 1)
        self.assertFalse(truncated)
        self.assertEqual(malformed_count, 0)
        self.assertIsNone(first_error)
        self.assertEqual(download.call_count, 2)

        with tempfile.TemporaryDirectory() as directory:
            with patch.object(
                scale_check, "_artifact_pages", return_value=[artifact]
            ), patch.object(
                scale_check,
                "_download_artifact",
                side_effect=OSError("persistent read failure"),
            ) as download:
                with self.assertRaisesRegex(
                    scale_check.PersistentReadError, "after one retry"
                ):
                    scale_check.fetch_history(
                        "https://api.github.com",
                        "token",
                        "owner/repo",
                        Path(directory) / "history.json",
                    )

        self.assertEqual(download.call_count, 2)

    def test_missing_base_binary_has_an_actionable_error(self):
        self.require_implementation()
        records = [make_sample() for _ in range(20)]
        artifacts = []
        archives = {}
        for index, sample in enumerate(records):
            sample["created_at"] = f"2026-11-{index + 1:02d}T00:00:00Z"
            artifact_id = index + 1
            artifacts.append(
                {
                    "id": artifact_id,
                    "expired": False,
                    "created_at": sample["created_at"],
                    "workflow_run": {"head_branch": "dev"},
                }
            )
            archive = BytesIO()
            with zipfile.ZipFile(archive, "w") as bundle:
                bundle.writestr(
                    "desktop-scale-sample.json", json.dumps(sample).encode()
                )
            archives[artifact_id] = archive.getvalue()
        with tempfile.TemporaryDirectory() as directory:
            with patch.object(
                scale_check,
                "_artifact_pages",
                return_value=artifacts,
            ), patch.object(
                scale_check,
                "_api_json",
                return_value={"workflow_runs": []},
            ), patch.object(
                scale_check,
                "_download_artifact",
                side_effect=lambda _api, _token, _repo, artifact_id, **_kwargs: archives[
                    artifact_id
                ],
            ):
                with self.assertRaisesRegex(
                    scale_check.ScaleCheckError,
                    "PR base SHA base-sha.*cannot be checked",
                ):
                    scale_check.fetch_baseline(
                        "https://api.github.com",
                        "token",
                        "owner/repo",
                        "base-sha",
                        Path(directory) / "history.json",
                        Path(directory) / "base",
                        require_binary=True,
                    )

    def test_base_binary_download_retries_once_and_fails_after_the_second_error(self):
        self.require_implementation()
        binary_archive = BytesIO()
        with zipfile.ZipFile(binary_archive, "w") as bundle:
            bundle.writestr("Teagram", b"dev app")
        archive_bytes = binary_archive.getvalue()
        stdout = StringIO()

        def api_json(_api, _token, endpoint, query=None):
            if endpoint.endswith("/actions/runs"):
                return {
                    "workflow_runs": [
                        {
                            "id": 456,
                            "head_sha": "base-sha",
                            "head_branch": "dev",
                            "path": ".github/workflows/linux.yml",
                            "status": "completed",
                            "conclusion": "success",
                            "created_at": "2026-11-22T00:00:00Z",
                        }
                    ]
                }
            return {
                "artifacts": [
                    {"id": 100, "name": "Teagram", "expired": False}
                ]
            }

        with tempfile.TemporaryDirectory() as directory:
            with patch.object(
                scale_check, "_api_json", side_effect=api_json
            ), patch.object(
                scale_check,
                "_download_artifact",
                side_effect=[scale_check.ScaleCheckError("temporary"), archive_bytes],
            ) as download:
                with redirect_stdout(stdout):
                    status = scale_check.main(
                        [
                            "fetch-binary",
                            "--api-url",
                            "https://api.github.com",
                            "--token",
                            "token",
                            "--repository",
                            "owner/repo",
                            "--base-sha",
                            "base-sha",
                            "--binary-directory",
                            str(Path(directory) / "base"),
                        ]
                    )

            self.assertEqual(status, 0)
            self.assertIn("binary_available=true", stdout.getvalue())
            self.assertEqual(
                (Path(directory) / "base" / "Teagram").read_bytes(), b"dev app"
            )
            self.assertEqual(download.call_count, 2)

        stderr = StringIO()
        with patch.object(
            scale_check, "_api_json", side_effect=api_json
        ), patch.object(
            scale_check,
            "_download_artifact",
            side_effect=[scale_check.ScaleCheckError("first"), scale_check.ScaleCheckError("second")],
        ) as download:
            with redirect_stderr(stderr):
                status = scale_check.main(
                    [
                        "fetch-binary",
                        "--api-url",
                        "https://api.github.com",
                        "--token",
                        "token",
                        "--repository",
                        "owner/repo",
                        "--base-sha",
                        "base-sha",
                        "--binary-directory",
                        "unused-binary-directory",
                    ]
                )

        self.assertEqual(status, 2)
        self.assertIn("after one retry", stderr.getvalue())
        self.assertEqual(download.call_count, 2)

    def test_artifact_reads_are_capped_and_history_cut_short_is_reported(self):
        self.require_implementation()
        artifacts = []
        archives = {}
        for index in range(5):
            sample = make_sample()
            sample["created_at"] = f"2026-11-{index + 1:02d}T00:00:00Z"
            artifact_id = index + 1
            artifacts.append(
                {
                    "id": artifact_id,
                    "expired": False,
                    "created_at": sample["created_at"],
                    "workflow_run": {"head_branch": "dev"},
                }
            )
            archive = BytesIO()
            with zipfile.ZipFile(archive, "w") as bundle:
                bundle.writestr(
                    "desktop-scale-sample.json", json.dumps(sample).encode()
                )
            archives[artifact_id] = archive.getvalue()
        downloaded = []

        with tempfile.TemporaryDirectory() as directory:
            with patch.object(scale_check, "MAX_DEV_ARTIFACT_READS", 3), patch.object(
                scale_check, "_artifact_pages", return_value=artifacts
            ), patch.object(
                scale_check,
                "_download_artifact",
                side_effect=lambda _api, _token, _repo, artifact_id, **_kwargs: (
                    downloaded.append(artifact_id) or archives[artifact_id]
                ),
            ):
                records, binary_found, history_truncated, _, _ = scale_check.fetch_baseline(
                    "https://api.github.com",
                    "token",
                    "owner/repo",
                    "base-sha",
                    Path(directory) / "history.json",
                )

        self.assertEqual(len(downloaded), 3)
        self.assertEqual(downloaded, [5, 4, 3])
        self.assertEqual(len(records), 3)
        self.assertFalse(binary_found)
        self.assertTrue(history_truncated)
        result = scale_check.evaluate(
            records,
            [],
            [make_sample()],
            history_truncated=history_truncated,
        )
        summary = scale_check.format_summary(result, make_sample())
        self.assertIn("History was cut short", summary)

    def test_example_below_two_milliseconds_passes_and_above_fails(self):
        self.require_implementation()
        records = []
        deviation = 0.4 / 1.4826
        for index in range(20):
            value = 10.0 - deviation if index < 10 else 10.0 + deviation
            sample = make_sample(one_ms=value, hundred_ms=11.0)
            sample["created_at"] = f"2026-11-{index + 1:02d}T00:00:00Z"
            records.append(sample)
        base = [make_sample(one_ms=9.8), make_sample(one_ms=10.2)]
        below = [make_sample(one_ms=11.7), make_sample(one_ms=12.1)]
        above = [make_sample(one_ms=11.9), make_sample(one_ms=12.3)]

        passes = scale_check.evaluate(records, base, below)
        fails = scale_check.evaluate(records, base, above)

        self.assertAlmostEqual(passes["rows"]["cache read x100"]["noise_one_ms"], 0.4)
        self.assertFalse(passes["failures"])
        self.assertTrue(any("cache read x100" in failure for failure in fails["failures"]))

    def test_scale_ratio_uses_sample_median_and_reports_spread(self):
        self.require_implementation()
        scenario = "contact change + name lookup"
        history = [make_sample() for _ in range(scale_check.MIN_DEV_RUNS)]
        base = [make_sample() for _ in range(3)]
        head = [make_sample() for _ in range(3)]
        for sample, one_ms, hundred_ms in zip(
            head, (2.0, 4.0, 30.0), (2.8, 12.0, 12.0)
        ):
            sample["scenarios"][scenario].update(
                {"one_ms": one_ms, "hundred_ms": hundred_ms}
            )

        result = scale_check.evaluate(history, base, head)
        row = result["rows"][scenario]
        summary = scale_check.format_summary(result, head[-1])

        self.assertFalse(result["failures"])
        self.assertEqual(row["ratio"], 1.4)
        self.assertEqual(row["ratio_sample_count"], 3)
        self.assertEqual(row["ratio_min"], 0.4)
        self.assertEqual(row["ratio_max"], 3.0)
        self.assertEqual(row["head_hundred_ms"] / row["head_one_ms"], 3.0)
        self.assertIn(
            "| contact change + name lookup | 10.00 ms → 4.00 ms | "
            "12.00 ms → 12.00 ms | 1.40x (n=3; range 0.40–3.00x) |",
            summary,
        )

    def test_scale_ratio_self_test_passes_no_change_and_fails_at_twofold(self):
        self.require_implementation()
        history = [make_sample() for _ in range(scale_check.MIN_DEV_RUNS)]
        base = [make_sample() for _ in range(3)]
        unchanged = [make_sample() for _ in range(3)]
        unchanged_result = scale_check.evaluate(history, base, unchanged)
        self.assertFalse(unchanged_result["failures"])

        for scenario in scale_check.SCENARIOS:
            if scenario in scale_check.RATIO_EXEMPT_SCENARIOS:
                continue
            with self.subTest(scenario=scenario):
                doubled = [make_sample() for _ in range(3)]
                for sample in doubled:
                    sample["scenarios"][scenario].update(
                        {"one_ms": 10.0, "hundred_ms": 20.0}
                    )
                doubled_result = scale_check.evaluate(history, base, doubled)

                self.assertTrue(
                    any(
                        scenario in failure and "1.5x" in failure
                        for failure in doubled_result["failures"]
                    )
                )

    def test_three_sigma_noise_term_can_allow_a_two_point_five_ms_increase(self):
        self.require_implementation()
        records = []
        for index in range(20):
            value = 9.0 if index < 10 else 11.0
            sample = make_sample(one_ms=value, hundred_ms=12.0)
            sample["created_at"] = f"2026-11-{index + 1:02d}T00:00:00Z"
            records.append(sample)
        base = [make_sample(one_ms=10.0), make_sample(one_ms=10.0)]
        head = [make_sample(one_ms=12.5), make_sample(one_ms=12.5)]

        result = scale_check.evaluate(records, base, head)

        self.assertAlmostEqual(
            result["rows"]["cache read x100"]["noise_one_ms"], 1.4826
        )
        self.assertFalse(result["failures"])

    def test_fifteen_percent_noise_term_can_allow_a_five_point_five_ms_increase(self):
        self.require_implementation()
        records = []
        deviation = 0.1 / 1.4826
        for index in range(20):
            value = 40.0 - deviation if index < 10 else 40.0 + deviation
            sample = make_sample(one_ms=value, hundred_ms=48.0)
            sample["created_at"] = f"2026-11-{index + 1:02d}T00:00:00Z"
            records.append(sample)
        base = [make_sample(one_ms=40.0, hundred_ms=48.0)] * 2
        head = [make_sample(one_ms=45.5, hundred_ms=48.0)] * 2

        result = scale_check.evaluate(records, base, head)

        self.assertAlmostEqual(result["rows"]["cache read x100"]["noise_one_ms"], 0.1)
        self.assertFalse(result["failures"])

    def test_robust_sigma_ignores_one_high_dev_outlier(self):
        self.require_implementation()
        scenario = "cache read x100"
        records = [make_sample() for _ in range(20)]
        records[-1]["scenarios"][scenario]["one_ms"] = 30.0
        base = [make_sample(), make_sample()]
        head = [make_sample(), make_sample()]
        for sample in head:
            sample["scenarios"][scenario]["one_ms"] = 13.0

        result = scale_check.evaluate(records, base, head)

        self.assertEqual(result["rows"][scenario]["noise_one_ms"], 0.0)
        self.assertTrue(
            any(scenario in failure and "3.00 ms" in failure for failure in result["failures"])
        )

    def test_nineteen_dev_runs_remain_report_only_even_for_timing_failures(self):
        self.require_implementation()
        records = [make_sample() for _ in range(19)]
        base = [make_sample()]
        head = [make_sample(one_ms=20.0, hundred_ms=24.0, stalls=1)]

        result = scale_check.evaluate(records, base, head)
        summary = scale_check.format_summary(result, head[-1])

        self.assertEqual(result["calibrating"], 19)
        self.assertFalse(result["failures"])
        self.assertIn("calibrating: 19/20", summary)

    def test_calibrating_ratio_gate_covers_required_scenarios(self):
        self.require_implementation()
        scenarios = (
            "messages.getDialogs page (100 dialogs)",
            "contact change + name lookup",
            "updates.getDifference (1,000 messages; 50 / 5,000 dialogs)",
        )
        history = [make_sample() for _ in range(scale_check.MIN_DEV_RUNS - 1)]

        for scenario in scenarios:
            with self.subTest(scenario=scenario):
                head = [make_sample(), make_sample()]
                for sample, hundred_ms in zip(head, (14.0, 18.0)):
                    sample["scenarios"][scenario].update(
                        {"one_ms": 10.0, "hundred_ms": hundred_ms}
                    )

                result = scale_check.evaluate(
                    history,
                    [make_sample(), make_sample()],
                    head,
                    report_only=True,
                    enforce_calibration_ratio=True,
                )

                self.assertTrue(result["report_only"])
                self.assertEqual(result["calibrating"], 19)
                self.assertTrue(
                    any(
                        scenario in failure and "1.60x" in failure
                        for failure in result["failures"]
                    )
                )

    def test_calibrating_pair_median_suppresses_one_ratio_outlier(self):
        self.require_implementation()
        scenarios = (
            "messages.getDialogs page (100 dialogs)",
            "contact change + name lookup",
            "updates.getDifference (1,000 messages; 50 / 5,000 dialogs)",
        )
        history = [make_sample() for _ in range(scale_check.MIN_DEV_RUNS - 1)]

        for scenario in scenarios:
            with self.subTest(scenario=scenario):
                head = [make_sample(), make_sample()]
                for sample, hundred_ms in zip(head, (15.1, 12.9)):
                    sample["scenarios"][scenario].update(
                        {"one_ms": 10.0, "hundred_ms": hundred_ms}
                    )

                result = scale_check.evaluate(
                    history,
                    [make_sample(), make_sample()],
                    head,
                    report_only=True,
                    enforce_calibration_ratio=True,
                )

                self.assertAlmostEqual(result["rows"][scenario]["ratio"], 1.4)
                self.assertFalse(
                    any(scenario in failure for failure in result["failures"])
                )

    def test_calibrating_single_sample_is_not_ratio_gated_without_pr_flag(self):
        self.require_implementation()
        history = [make_sample() for _ in range(scale_check.MIN_DEV_RUNS - 1)]
        head = [make_sample()]
        scenario = "updates.getDifference (1,000 messages; 50 / 5,000 dialogs)"
        head[0]["scenarios"][scenario].update(
            {"one_ms": 10.0, "hundred_ms": 16.0}
        )

        result = scale_check.evaluate(
            history, [make_sample()], head, report_only=True
        )

        self.assertFalse(
            any(
                scenario in failure and "1.5x" in failure
                for failure in result["failures"]
            )
        )
        with self.assertRaisesRegex(
            scale_check.ScaleCheckError, "require two head samples"
        ):
            scale_check.evaluate(
                history,
                [make_sample()],
                head,
                report_only=True,
                enforce_calibration_ratio=True,
            )

    def test_calibrating_summary_reports_the_ratios_used_by_the_gate(self):
        self.require_implementation()
        scenario = "messages.getDialogs page (100 dialogs)"
        history = [make_sample() for _ in range(scale_check.MIN_DEV_RUNS - 1)]
        head = [make_sample() for _ in range(3)]
        for sample, hundred_ms in zip(head, (16.0, 20.0, 14.0)):
            sample["scenarios"][scenario].update(
                {"one_ms": 10.0, "hundred_ms": hundred_ms}
            )

        result = scale_check.evaluate(
            history,
            [make_sample(), make_sample()],
            head,
            report_only=True,
            enforce_calibration_ratio=True,
        )
        summary = scale_check.format_summary(result, head[-1])

        self.assertIn(
            "The 1.5x cap for dialogs, contact change and update burst "
            "uses median PR head ratios.",
            summary,
        )
        self.assertTrue(
            any(
                scenario in failure and "1.60x" in failure
                for failure in result["failures"]
            )
        )
        self.assertIn(
            "| messages.getDialogs page (100 dialogs) | n/a → 10.00 ms | "
            "n/a → 14.00 ms | 1.60x (n=3; range 1.40–2.00x) | "
            "50 ms main-thread step | calibrating: 19/20 |",
            summary,
        )

    def test_uncalibrated_pr_uses_two_head_samples_for_ratio_gate(self):
        self.require_implementation()
        runner = (
            Path(__file__).parents[2]
            / ".github/scripts/run_desktop_scale_check.sh"
        )
        history = [make_sample() for _ in range(scale_check.MIN_DEV_RUNS - 1)]
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            repo_root, _runner_temp, env = make_runner_harness(root, history)
            result = subprocess.run(
                ["bash", str(runner)],
                cwd=repo_root,
                env=env,
                capture_output=True,
                text=True,
                check=False,
            )
            calls = (root / "docker-calls.txt").read_text().splitlines()
            fetch_calls = (root / "fetch-calls.txt").read_text().splitlines()
            evaluate_calls = (root / "evaluate-calls.txt").read_text().splitlines()
            summary = (root / "step-summary.md").read_text()

        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        self.assertEqual(len(calls), 2)
        self.assertEqual(
            [line.split()[1] for line in calls],
            [
                "/usr/src/tdesktop/out/Debug/Teagram",
                "/usr/src/tdesktop/out/Debug/Teagram",
            ],
        )
        self.assertEqual(fetch_calls, ["fetch"])
        self.assertIn("--enforce-calibration-ratio", evaluate_calls[0])
        self.assertIn(
            "| updates.getDifference (1,000 messages; 50 / 5,000 dialogs) | "
            "n/a → 10.00 ms | n/a → 12.00 ms | "
            "1.20x (n=2; range 1.20–1.20x) |",
            summary,
        )

    def test_uncalibrated_pr_retries_with_a_third_head_sample_only(self):
        self.require_implementation()
        runner = (
            Path(__file__).parents[2]
            / ".github/scripts/run_desktop_scale_check.sh"
        )
        history = [make_sample() for _ in range(scale_check.MIN_DEV_RUNS - 1)]
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            repo_root, _runner_temp, env = make_runner_harness(root, history)
            env["MOCK_DOCKER_RATIO_COUNTS"] = "1=16.00,2=16.00"
            result = subprocess.run(
                ["bash", str(runner)],
                cwd=repo_root,
                env=env,
                capture_output=True,
                text=True,
                check=False,
            )
            calls = (root / "docker-calls.txt").read_text().splitlines()
            fetch_calls = (root / "fetch-calls.txt").read_text().splitlines()
            summary = (root / "step-summary.md").read_text()

        self.assertEqual(result.returncode, 1, result.stdout + result.stderr)
        self.assertEqual(len(calls), 3)
        self.assertTrue(
            all(
                line.split()[1] == "/usr/src/tdesktop/out/Debug/Teagram"
                for line in calls
            )
        )
        self.assertEqual(fetch_calls, ["fetch"])
        self.assertIn("1.60x (n=3; range 1.20–1.60x)", summary)

    def test_uncalibrated_pr_retry_can_rescue_two_sample_ratio_median(self):
        self.require_implementation()
        runner = (
            Path(__file__).parents[2]
            / ".github/scripts/run_desktop_scale_check.sh"
        )
        history = [make_sample() for _ in range(scale_check.MIN_DEV_RUNS - 1)]
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            repo_root, _runner_temp, env = make_runner_harness(root, history)
            env["MOCK_DOCKER_RATIO_COUNTS"] = "1=18.00,2=13.00,3=12.00"
            result = subprocess.run(
                ["bash", str(runner)],
                cwd=repo_root,
                env=env,
                capture_output=True,
                text=True,
                check=False,
            )
            calls = (root / "docker-calls.txt").read_text().splitlines()
            fetch_calls = (root / "fetch-calls.txt").read_text().splitlines()
            summary = (root / "step-summary.md").read_text()

        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        self.assertEqual(len(calls), 3)
        self.assertTrue(
            all(
                line.split()[1] == "/usr/src/tdesktop/out/Debug/Teagram"
                for line in calls
            )
        )
        self.assertEqual(fetch_calls, ["fetch"])
        self.assertIn("1.30x (n=3; range 1.20–1.80x)", summary)

    def test_linux_workflow_allows_the_calibrated_six_run_retry(self):
        workflow = Path(__file__).parents[1] / "workflows/linux.yml"

        self.assertIn(
            'DESKTOP_SCALE_RUN_BUDGET_SECONDS: "270"',
            workflow.read_text(),
        )

    def test_contact_load_ceiling_applies_during_and_after_calibration(self):
        self.require_implementation()
        base = [make_sample(), make_sample()]
        head = [make_sample(), make_sample()]
        for sample in head:
            sample["scenarios"]["contacts.getContacts full response"][
                "hundred_ms"
            ] = 1003.61

        cases = ((19, False), (20, True), (20, False))
        for history_count, report_only in cases:
            with self.subTest(
                history_count=history_count, report_only=report_only
            ):
                result = scale_check.evaluate(
                    [make_sample() for _ in range(history_count)],
                    base,
                    head,
                    report_only=report_only,
                )

                self.assertTrue(
                    any(
                        "contacts.getContacts full response" in failure
                        and "1003.61 ms" in failure
                        and "500 ms" in failure
                        for failure in result["failures"]
                    )
                )

    def test_contact_load_uses_its_ceiling_instead_of_the_scale_ratio(self):
        self.require_implementation()
        scenario = "contacts.getContacts full response"

        def realistic_contact_load(sample):
            sample["scenarios"][scenario].update(
                {"one_ms": 11.17, "hundred_ms": 300.23}
            )

        history = [make_sample() for _ in range(scale_check.MIN_DEV_RUNS)]
        base = [make_sample(), make_sample()]
        head = [make_sample(), make_sample()]
        for sample in [*history, *base, *head]:
            realistic_contact_load(sample)

        result = scale_check.evaluate(history, base, head)

        self.assertAlmostEqual(
            result["rows"][scenario]["ratio"], 300.23 / 11.17
        )
        self.assertFalse(
            any(
                scenario in failure and "1.5x" in failure
                for failure in result["failures"]
            )
        )
        self.assertFalse(
            any(scenario in failure and "500 ms" in failure for failure in result["failures"])
        )

    def test_absolute_budget_and_scale_ratio_fail_after_calibration(self):
        self.require_implementation()
        records = [make_sample() for _ in range(20)]
        base = [make_sample(), make_sample()]

        absolute = scale_check.evaluate(
            records, base, [make_sample(stalls=1), make_sample()]
        )
        ratio = scale_check.evaluate(
            records,
            base,
            [make_sample(hundred_ms=16.0), make_sample(hundred_ms=16.0)],
        )

        self.assertTrue(any("50 ms" in failure for failure in absolute["failures"]))
        self.assertTrue(any("1.5x" in failure for failure in ratio["failures"]))

        update_scenario = (
            "updates.getDifference (1,000 messages; 50 / 5,000 dialogs)"
        )
        update_head = [make_sample(), make_sample()]
        for sample in update_head:
            sample["scenarios"][update_scenario].update(
                {
                    "one_ms": 203.65,
                    "hundred_ms": 2297.16,
                    "one_stalls": 1,
                    "hundred_stalls": 1,
                }
            )
        update_result = scale_check.evaluate(records, base, update_head)

        self.assertTrue(
            any(update_scenario in failure for failure in update_result["failures"])
        )

    def test_updates_difference_cannot_gain_a_dev_baseline_exception(self):
        self.require_implementation()
        scenario = "updates.getDifference (1,000 messages; 50 / 5,000 dialogs)"
        records = [make_sample() for _ in range(20)]
        for record in records:
            record["scenarios"][scenario].update(
                {
                    "one_ms": 203.65,
                    "hundred_ms": 2297.16,
                    "one_stalls": 1,
                    "hundred_stalls": 1,
                }
            )
        head = [make_sample(), make_sample()]
        for sample in head:
            sample["scenarios"][scenario].update(
                {
                    "one_ms": 203.65,
                    "hundred_ms": 2297.16,
                    "one_stalls": 1,
                    "hundred_stalls": 1,
                }
            )
        result = scale_check.evaluate(records, [make_sample(), make_sample()], head)

        self.assertNotIn(scenario, result["exceptions"])
        self.assertTrue(any(scenario in failure for failure in result["failures"]))
        self.assertTrue(
            any("median 100x/1x ratio" in failure for failure in result["failures"])
        )

    def test_new_scenarios_defer_ratio_gate_until_their_baseline_calibrates(self):
        self.require_implementation()
        scenarios = [
            "private history page (1M messages; 20 / 2,000 loaded)",
            "jump to date in 1M-message history",
            "group media page (200K messages; 20 / 2,000 loaded)",
            "messages.searchGlobal page (100 hits; 50 / 5,000 dialogs)",
        ]
        legacy = scale_check.parse_report(REPORT)
        legacy["created_at"] = "2026-11-10T00:00:00Z"
        history = []
        for index in range(scale_check.MIN_DEV_RUNS):
            record = dict(legacy)
            record["created_at"] = f"2026-11-{index + 1:02d}T00:00:00Z"
            history.append(record)

        head_runs = []
        for index in range(2):
            sample = scale_check.parse_report(EXTENDED_REPORT)
            sample["created_at"] = f"2026-11-{index + 1:02d}T01:00:00Z"
            for scenario in scenarios:
                sample["scenarios"][scenario]["hundred_ms"] = 16.0
                sample["scenarios"][scenario]["one_stalls"] = 1
            head_runs.append(sample)

        result = scale_check.evaluate(history, [legacy, legacy], head_runs)
        summary = scale_check.format_summary(result, head_runs[-1])

        self.assertIn(
            "| private history page (1M messages; 20 / 2,000 loaded) | "
            "n/a → 10.00 ms | n/a → 16.00 ms | "
            "1.60x (n=2; range 1.60–1.60x) | "
            "50 ms main-thread step | calibrating: 0/20 |",
            summary,
        )

        for scenario in scenarios:
            with self.subTest(scenario=scenario):
                row_failures = [
                    failure for failure in result["failures"] if scenario in failure
                ]
                self.assertEqual(result["rows"][scenario]["baseline_count"], 0)
                self.assertFalse(any("1.5x" in failure for failure in row_failures))
                self.assertTrue(any("exceeded 50 ms" in failure for failure in row_failures))

    def test_retry_absolute_budget_uses_only_the_retry_head_sample(self):
        self.require_implementation()
        records = [make_sample() for _ in range(20)]
        base = [make_sample(), make_sample()]
        first_pair = [make_sample(stalls=1), make_sample()]
        clean_retry = make_sample()
        stalled_retry = make_sample(stalls=1)

        clean = scale_check.evaluate(
            records,
            base,
            [*first_pair, clean_retry],
            absolute_budget_head_runs=[clean_retry],
        )
        reproduced = scale_check.evaluate(
            records,
            base,
            [*first_pair, stalled_retry],
            absolute_budget_head_runs=[stalled_retry],
        )

        self.assertFalse(any("50 ms" in failure for failure in clean["failures"]))
        self.assertTrue(any("50 ms" in failure for failure in reproduced["failures"]))

    def test_dev_baseline_exceptions_are_named_and_report_only(self):
        self.require_implementation()
        records = [make_sample() for _ in range(20)]
        for record in records:
            record["scenarios"]["cache read x100"]["one_stalls"] = 1
        head = [make_sample(stalls=1), make_sample(stalls=1)]

        result = scale_check.evaluate(records, head, head)
        summary = scale_check.format_summary(result, head[-1])

        self.assertIn("cache read x100", result["exceptions"])
        self.assertFalse(any("cache read x100" in item for item in result["failures"]))
        self.assertIn("Additional dev-baseline exceptions", summary)
        self.assertIn("::warning::", "\n".join(scale_check.format_annotations(result)))

    def test_one_dev_stall_does_not_exempt_a_head_regression(self):
        self.require_implementation()
        scenario = "cache read x100"
        records = [make_sample() for _ in range(20)]
        records[0]["scenarios"][scenario]["one_stalls"] = 1
        base = [make_sample(), make_sample()]
        head = [make_sample(), make_sample()]
        for sample in head:
            sample["scenarios"][scenario]["hundred_ms"] = 16.0

        result = scale_check.evaluate(records, base, head)

        self.assertNotIn(scenario, result["exceptions"])
        self.assertTrue(
            any(
                scenario in failure and "1.5x" in failure
                for failure in result["failures"]
            )
        )

    def test_dev_stall_exception_requires_more_than_half_the_runs(self):
        self.require_implementation()
        scenario = "cache read x100"
        base = [make_sample(), make_sample()]
        head = [make_sample(), make_sample()]

        results = {}
        for stalled_count in (10, 11):
            records = [make_sample() for _ in range(20)]
            for record in records[:stalled_count]:
                record["scenarios"][scenario]["one_stalls"] = 1
            results[stalled_count] = scale_check.evaluate(records, base, head)

        self.assertNotIn(scenario, results[10]["exceptions"])
        self.assertIn(scenario, results[11]["exceptions"])

    def test_contact_scenarios_do_not_get_baseline_exceptions(self):
        self.require_implementation()
        records = [make_sample() for _ in range(20)]
        base = [make_sample(), make_sample()]
        fixed_scenarios = (
            "contacts.getContacts full response",
            "contact change + name lookup",
        )
        for record in records:
            for name in fixed_scenarios:
                record["scenarios"][name]["one_stalls"] = 1

        absolute_head = [make_sample(), make_sample()]
        for sample in absolute_head:
            for name in fixed_scenarios:
                sample["scenarios"][name]["one_stalls"] = 1
        absolute = scale_check.evaluate(records, base, absolute_head)

        ratio_head = [make_sample(), make_sample()]
        for sample in ratio_head:
            for name in fixed_scenarios:
                sample["scenarios"][name]["hundred_ms"] = 16.0
        ratio = scale_check.evaluate(records, base, ratio_head)

        for name in fixed_scenarios:
            self.assertNotIn(name, absolute["exceptions"])
            self.assertTrue(
                any(
                    name in failure and "50 ms" in failure
                    for failure in absolute["failures"]
                )
            )
        for name in fixed_scenarios:
            self.assertNotIn(name, ratio["exceptions"])
        self.assertTrue(
            any(
                "contact change + name lookup" in failure and "1.5x" in failure
                for failure in ratio["failures"]
            )
        )
        self.assertFalse(
            any(
                "contacts.getContacts full response" in failure
                and "1.5x" in failure
                for failure in ratio["failures"]
            )
        )

    def test_dialogs_regression_stays_blocking_with_slow_dev_history(self):
        self.require_implementation()
        scenario = "messages.getDialogs page (100 dialogs)"
        records = [make_sample() for _ in range(20)]
        for record in records:
            record["scenarios"][scenario]["one_stalls"] = 1
        base = [make_sample(), make_sample()]
        head = [make_sample(), make_sample()]
        for sample in head:
            sample["scenarios"][scenario].update(
                {
                    "one_ms": 20.0,
                    "hundred_ms": 35.0,
                    "one_stalls": 1,
                    "hundred_stalls": 1,
                }
            )

        result = scale_check.evaluate(records, base, head)

        self.assertNotIn(scenario, result["exceptions"])
        failures = [item for item in result["failures"] if scenario in item]
        self.assertTrue(any("50 ms" in item for item in failures))
        self.assertTrue(any("1.5x" in item for item in failures))

    def test_known_baseline_exception_lifts_when_dev_timings_are_clear(self):
        self.require_implementation()
        records = [make_sample() for _ in range(20)]
        base = [make_sample(), make_sample()]
        head = [make_sample(), make_sample()]
        for sample in head:
            sample["scenarios"]["messages.getDialogs page (100 dialogs)"][
                "one_stalls"
            ] = 1

        result = scale_check.evaluate(records, base, head)

        scenario = "messages.getDialogs page (100 dialogs)"
        self.assertNotIn(scenario, result["exceptions"])
        self.assertTrue(any(scenario in failure for failure in result["failures"]))

    def test_evaluate_cli_returns_one_only_for_timing_thresholds(self):
        self.require_implementation()
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            history = [make_sample() for _ in range(20)]
            history_path = root / "history.json"
            history_path.write_text(json.dumps(history))
            base_paths = []
            passing_head_paths = []
            failing_head_paths = []
            for index in range(2):
                base_path = root / f"base-{index}.json"
                passing_path = root / f"passing-head-{index}.json"
                failing_path = root / f"failing-head-{index}.json"
                base_path.write_text(json.dumps(make_sample()))
                passing_path.write_text(json.dumps(make_sample()))
                failing_path.write_text(json.dumps(make_sample(one_ms=13.0)))
                base_paths.append(base_path)
                passing_head_paths.append(passing_path)
                failing_head_paths.append(failing_path)

            def evaluate_cli(head_paths, name):
                command = [
                    sys.executable,
                    str(Path(__file__).with_name("desktop_scale_check.py")),
                    "evaluate",
                    "--history",
                    str(history_path),
                    "--output",
                    str(root / f"{name}-evaluation.json"),
                ]
                for path in base_paths:
                    command.extend(["--base", str(path)])
                for path in head_paths:
                    command.extend(["--head", str(path)])
                return subprocess.run(
                    command, capture_output=True, text=True, check=False
                )

            passed = evaluate_cli(passing_head_paths, "passed")
            failed = evaluate_cli(failing_head_paths, "failed")

        self.assertEqual(passed.returncode, 0, passed.stderr)
        self.assertEqual(failed.returncode, 1, failed.stderr)

    def test_missing_sample_cli_error_is_not_a_threshold_failure(self):
        self.require_implementation()
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            history = root / "history.json"
            history.write_text("[]")
            result = subprocess.run(
                [
                    sys.executable,
                    str(Path(__file__).with_name("desktop_scale_check.py")),
                    "evaluate",
                    "--history",
                    str(history),
                    "--head",
                    str(root / "missing-head.json"),
                    "--output",
                    str(root / "evaluation.json"),
                ],
                capture_output=True,
                text=True,
                check=False,
            )

        self.assertEqual(result.returncode, 2)
        self.assertIn("missing-head.json", result.stderr)

    def test_pr_retry_clears_an_initial_only_head_stall(self):
        self.require_implementation()
        repo_root = Path(__file__).parents[2]
        runner = repo_root / ".github/scripts/run_desktop_scale_check.sh"
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            history = [make_sample() for _ in range(20)]
            for index, sample in enumerate(history):
                sample["created_at"] = f"2026-11-{index + 1:02d}T00:00:00Z"
            repo_root, runner_temp, env = make_runner_harness(root, history)
            env["MOCK_DOCKER_STALL_COUNTS"] = "4"
            result = subprocess.run(
                ["bash", str(runner)],
                cwd=repo_root,
                env=env,
                capture_output=True,
                text=True,
                check=False,
            )

            calls = (root / "docker-calls.txt").read_text().splitlines()
            sample_names = sorted(
                path.name for path in runner_temp.glob("desktop-scale-*.json")
            )
            summary = (root / "step-summary.md").read_text()

        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        self.assertEqual(len(calls), 6)
        self.assertEqual(
            [line.split()[1] for line in calls],
            [
                "/desktop-scale/Teagram",
                "/usr/src/tdesktop/out/Debug/Teagram",
                "/desktop-scale/Teagram",
                "/usr/src/tdesktop/out/Debug/Teagram",
                "/desktop-scale/Teagram",
                "/usr/src/tdesktop/out/Debug/Teagram",
            ],
        )
        self.assertIn("desktop-scale-base-3.json", sample_names)
        self.assertIn("desktop-scale-head-3.json", sample_names)
        self.assertNotIn("desktop-scale-base-4.json", sample_names)
        self.assertIn("One additional interleaved pair was added", summary)
        self.assertNotIn("Timing failures:", summary)

    def test_pr_retry_keeps_a_reproduced_head_stall_blocking(self):
        self.require_implementation()
        runner = Path(__file__).parents[2] / ".github/scripts/run_desktop_scale_check.sh"
        history = [make_sample() for _ in range(20)]
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            repo_root, _runner_temp, env = make_runner_harness(root, history)
            env["MOCK_DOCKER_STALL_COUNTS"] = "4,6"
            result = subprocess.run(
                ["bash", str(runner)],
                cwd=repo_root,
                env=env,
                capture_output=True,
                text=True,
                check=False,
            )
            summary = (root / "step-summary.md").read_text()
            calls = (root / "docker-calls.txt").read_text().splitlines()

        self.assertEqual(result.returncode, 1, result.stdout + result.stderr)
        self.assertEqual(len(calls), 6)
        self.assertIn("Timing failures:", summary)
        self.assertIn("exceeded 50 ms", summary)

    def test_clean_blocking_pr_run_uses_two_pairs_and_passes(self):
        self.require_implementation()
        runner = Path(__file__).parents[2] / ".github/scripts/run_desktop_scale_check.sh"
        history = [make_sample() for _ in range(20)]
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            repo_root, _runner_temp, env = make_runner_harness(root, history)
            result = subprocess.run(
                ["bash", str(runner)],
                cwd=repo_root,
                env=env,
                capture_output=True,
                text=True,
                check=False,
            )
            calls = (root / "docker-calls.txt").read_text().splitlines()
            summary = (root / "step-summary.md").read_text()

        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        self.assertEqual(len(calls), 4)
        for scenario in (
            "private history page (1M messages; 20 / 2,000 loaded)",
            "jump to date in 1M-message history",
            "group media page (200K messages; 20 / 2,000 loaded)",
            "messages.searchGlobal page (100 hits; 50 / 5,000 dialogs)",
            "updates.getDifference (1,000 messages; 50 / 5,000 dialogs)",
        ):
            with self.subTest(scenario=scenario):
                budget = "50 ms main-thread step"
                self.assertIn(
                    f"| {scenario} | 10.00 ms → 10.00 ms | "
                    f"12.00 ms → 12.00 ms | "
                    f"1.20x (n=2; range 1.20–1.20x) | {budget} | "
                    "1x ±3σ 0.00 ms; 100x ±3σ 0.00 ms |",
                    summary,
                )

    def test_successful_app_exit_without_a_report_fails_without_a_sample(self):
        self.require_implementation()
        runner = Path(__file__).parents[2] / ".github/scripts/run_desktop_scale_check.sh"
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            repo_root, runner_temp, env = make_runner_harness(root)
            env["MOCK_DOCKER_NO_REPORT"] = "true"
            result = subprocess.run(
                ["bash", str(runner)],
                cwd=repo_root,
                env=env,
                capture_output=True,
                text=True,
                check=False,
            )
            sample_path = runner_temp / "desktop-scale-head-1.json"
            summary = (root / "step-summary.md").read_text()

        self.assertEqual(result.returncode, 2, result.stdout + result.stderr)
        self.assertFalse(sample_path.exists())
        self.assertIn("head-1 failed with status 2", summary)

    def test_binary_fetch_timeout_names_budget_and_rerun_action(self):
        self.require_implementation()
        history = [make_sample() for _ in range(20)]
        runner = Path(__file__).parents[2] / ".github/scripts/run_desktop_scale_check.sh"
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            repo_root, _runner_temp, env = make_runner_harness(root, history)
            env["MOCK_BINARY_STATUS"] = "124"
            result = subprocess.run(
                ["bash", str(runner)],
                cwd=repo_root,
                env=env,
                capture_output=True,
                text=True,
                check=False,
            )

        self.assertEqual(result.returncode, 124, result.stdout + result.stderr)
        self.assertIn("50-second budget", result.stdout)
        self.assertIn("re-run this job", result.stdout)

    def test_dev_run_records_sample_before_preserving_app_failure_status(self):
        self.require_implementation()
        runner = Path(__file__).parents[2] / ".github/scripts/run_desktop_scale_check.sh"
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            repo_root, runner_temp, env = make_runner_harness(root)
            env["GITHUB_EVENT_NAME"] = "push"
            env["GITHUB_REF"] = "refs/heads/dev"
            env["MOCK_DOCKER_STATUS"] = "42"
            result = subprocess.run(
                ["bash", str(runner)],
                cwd=repo_root,
                env=env,
                capture_output=True,
                text=True,
                check=False,
            )
            output = (root / "github-output.txt").read_text()
            sample_path = runner_temp / "desktop-scale-sample.json"
            sample_exists = sample_path.exists()
            sample = json.loads(sample_path.read_text()) if sample_exists else None
            docker_calls = (root / "docker-calls.txt").read_text().splitlines()
            fetch_calls = (root / "fetch-calls.txt").read_text()

        self.assertEqual(result.returncode, 42, result.stdout + result.stderr)
        self.assertIn("recorded=true", output)
        self.assertTrue(sample_exists)
        self.assertTrue(sample["valid"])
        self.assertEqual(len(docker_calls), 1)
        self.assertNotIn("fetch-binary", fetch_calls)

    def test_dev_fail_report_is_recorded_summarized_and_skipped_in_history(self):
        self.require_implementation()
        runner = Path(__file__).parents[2] / ".github/scripts/run_desktop_scale_check.sh"
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            repo_root, runner_temp, env = make_runner_harness(root)
            env["GITHUB_EVENT_NAME"] = "push"
            env["GITHUB_REF"] = "refs/heads/dev"
            env["MOCK_DOCKER_OUTCOME"] = "FAIL"
            env["MOCK_DOCKER_STATUS"] = "1"
            result = subprocess.run(
                ["bash", str(runner)],
                cwd=repo_root,
                env=env,
                capture_output=True,
                text=True,
                check=False,
            )
            output = (root / "github-output.txt").read_text()
            summary = (root / "step-summary.md").read_text()
            sample_path = runner_temp / "desktop-scale-sample.json"
            sample = json.loads(sample_path.read_text())
            archive = BytesIO()
            with zipfile.ZipFile(archive, "w") as bundle:
                bundle.writestr(scale_check.SAMPLE_FILE_NAME, json.dumps(sample))

            artifact = {
                "id": 1,
                "expired": False,
                "created_at": sample["created_at"],
                "workflow_run": {"head_branch": "dev"},
            }
            with patch.object(
                scale_check, "_artifact_pages", return_value=[artifact]
            ), patch.object(
                scale_check,
                "_download_artifact",
                return_value=archive.getvalue(),
            ):
                records, truncated, malformed_count, first_error = (
                    scale_check.fetch_history(
                        "https://api.github.com",
                        "token",
                        "owner/repo",
                        root / "history.json",
                    )
                )

        self.assertEqual(result.returncode, 3, result.stdout + result.stderr)
        self.assertIn("recorded=true", output)
        self.assertFalse(sample["valid"])
        self.assertEqual(sample["outcome"], "FAIL")
        self.assertIn("app report Outcome: FAIL; sample recorded as invalid", result.stdout)
        self.assertIn("Desktop scale run head-1 exited with status 1", result.stdout)
        self.assertNotIn("Could not parse the report", result.stdout)
        self.assertIn("app report Outcome: FAIL; sample recorded as invalid", summary)
        self.assertIn("| Scenario |", summary)
        self.assertEqual(records, [])
        self.assertFalse(truncated)
        self.assertEqual(malformed_count, 0)
        self.assertIsNone(first_error)

    def test_pr_invalid_report_maps_status_three_to_summary(self):
        self.require_implementation()
        runner = Path(__file__).parents[2] / ".github/scripts/run_desktop_scale_check.sh"
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            repo_root, _runner_temp, env = make_runner_harness(root)
            env["MOCK_DOCKER_OUTCOME"] = "FAIL"
            env["MOCK_DOCKER_STATUS"] = "1"
            result = subprocess.run(
                ["bash", str(runner)],
                cwd=repo_root,
                env=env,
                capture_output=True,
                text=True,
                check=False,
            )
            summary = (root / "step-summary.md").read_text()

        self.assertEqual(result.returncode, 3, result.stdout + result.stderr)
        self.assertIn("app report Outcome: FAIL; sample recorded as invalid", result.stdout)
        self.assertIn("Desktop scale run head-1 exited with status 1", result.stdout)
        self.assertIn("app report Outcome: FAIL; sample recorded as invalid", summary)
        self.assertNotIn("Could not parse the report", result.stdout)

    def test_history_fetch_errors_fall_back_to_report_only(self):
        self.require_implementation()
        runner = Path(__file__).parents[2] / ".github/scripts/run_desktop_scale_check.sh"
        for fetch_status in ("2", "124"):
            with self.subTest(fetch_status=fetch_status), tempfile.TemporaryDirectory() as directory:
                root = Path(directory)
                repo_root, _runner_temp, env = make_runner_harness(root)
                env["MOCK_FETCH_STATUS"] = fetch_status
                result = subprocess.run(
                    ["bash", str(runner)],
                    cwd=repo_root,
                    env=env,
                    capture_output=True,
                    text=True,
                    check=False,
                )
                summary = (root / "step-summary.md").read_text()

            self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
            self.assertIn("history could not be read", summary)
            if fetch_status == "124":
                self.assertIn("::error::", result.stdout)
                self.assertIn("timed out after 55 seconds", result.stdout)

    def test_binary_fetch_error_after_history_is_a_hard_failure(self):
        self.require_implementation()
        history = [make_sample() for _ in range(20)]
        runner = Path(__file__).parents[2] / ".github/scripts/run_desktop_scale_check.sh"
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            repo_root, _runner_temp, env = make_runner_harness(root, history)
            env["MOCK_BINARY_STATUS"] = "2"
            result = subprocess.run(
                ["bash", str(runner)],
                cwd=repo_root,
                env=env,
                capture_output=True,
                text=True,
                check=False,
            )
            summary = (root / "step-summary.md").read_text()
            fetch_calls = (root / "fetch-calls.txt").read_text().splitlines()

        self.assertEqual(result.returncode, 2, result.stdout + result.stderr)
        self.assertEqual(fetch_calls, ["fetch", "fetch-binary"])
        self.assertIn("PR base Teagram artifact fetch failed", result.stdout)
        self.assertIn("No timing verdict", summary)
        self.assertNotIn("report-only", summary)
        self.assertFalse((root / "docker-calls.txt").exists())

    def test_evaluation_error_summary_names_the_step_and_status(self):
        self.require_implementation()
        history = [make_sample() for _ in range(20)]
        runner = Path(__file__).parents[2] / ".github/scripts/run_desktop_scale_check.sh"
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            repo_root, _runner_temp, env = make_runner_harness(root, history)
            env["MOCK_EVALUATE_STATUS"] = "2"
            result = subprocess.run(
                ["bash", str(runner)],
                cwd=repo_root,
                env=env,
                capture_output=True,
                text=True,
                check=False,
            )
            summary = (root / "step-summary.md").read_text()

        self.assertEqual(result.returncode, 2, result.stdout + result.stderr)
        self.assertIn("evaluation failed with status 2", summary)
        self.assertNotIn("unknown", summary)

    def test_nonzero_run_without_report_returns_the_run_status(self):
        self.require_implementation()
        runner = Path(__file__).parents[2] / ".github/scripts/run_desktop_scale_check.sh"
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            repo_root, _runner_temp, env = make_runner_harness(root)
            env["MOCK_DOCKER_STATUS"] = "42"
            env["MOCK_DOCKER_FAIL_BEFORE_REPORT"] = "true"
            result = subprocess.run(
                ["bash", str(runner)],
                cwd=repo_root,
                env=env,
                capture_output=True,
                text=True,
                check=False,
            )
            summary = (root / "step-summary.md").read_text()

        self.assertEqual(result.returncode, 42, result.stdout + result.stderr)
        self.assertIn("head-1 failed with status 42", summary)
        self.assertNotIn("unknown", summary)
        self.assertNotIn("did not emit its report", result.stdout)

    def test_timeout_and_budget_exhaustion_paths_report_status_124(self):
        self.require_implementation()
        runner = Path(__file__).parents[2] / ".github/scripts/run_desktop_scale_check.sh"
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            repo_root, _runner_temp, env = make_runner_harness(root)
            env["DESKTOP_SCALE_RUN_BUDGET_SECONDS"] = "0"
            result = subprocess.run(
                ["bash", str(runner)],
                cwd=repo_root,
                env=env,
                capture_output=True,
                text=True,
                check=False,
            )
            summary = (root / "step-summary.md").read_text()
            self.assertFalse((root / "docker-calls.txt").exists())

        self.assertEqual(result.returncode, 124, result.stdout + result.stderr)
        self.assertIn("budget was exhausted", result.stdout)
        self.assertIn("head-1 failed with status 124", summary)

        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            repo_root, _runner_temp, env = make_runner_harness(root)
            timeout_stub = root / "bin" / "timeout"
            timeout_stub.write_text(
                textwrap.dedent(
                    """\
                    #!/usr/bin/env bash
                    if [[ "${MOCK_TIMEOUT_DOCKER_START_THEN_EXPIRE:-false}" == "true" \
                        && "${2:-}" == "docker" ]]; then
                      shift
                      "$@"
                      docker_status=$?
                      if (( docker_status != 0 )); then
                        exit "$docker_status"
                      fi
                      exit 124
                    fi
                    exec /usr/bin/timeout "$@"
                    """
                )
            )
            timeout_stub.chmod(0o755)
            env["MOCK_TIMEOUT_DOCKER_START_THEN_EXPIRE"] = "true"
            result = subprocess.run(
                ["bash", str(runner)],
                cwd=repo_root,
                env=env,
                capture_output=True,
                text=True,
                check=False,
            )
            summary = (root / "step-summary.md").read_text()
            docker_calls = (root / "docker-calls.txt").read_text().splitlines()
            self.assertFalse((root / "evaluate-calls.txt").exists())

        self.assertEqual(result.returncode, 124, result.stdout + result.stderr)
        self.assertIn("exit 124", result.stdout)
        self.assertIn("head-1 failed with status 124", summary)
        self.assertEqual(docker_calls, ["1 /usr/src/tdesktop/out/Debug/Teagram"])

    def test_unexpected_cli_error_prints_a_traceback(self):
        self.require_implementation()
        stderr = StringIO()
        with patch.object(
            scale_check, "_cmd_annotate", side_effect=RuntimeError("unexpected bug")
        ), redirect_stderr(stderr):
            status = scale_check.main(["annotate", "--evaluation", "unused.json"])

        self.assertEqual(status, 2)
        self.assertIn("Traceback (most recent call last)", stderr.getvalue())
        self.assertIn("RuntimeError: unexpected bug", stderr.getvalue())


if __name__ == "__main__":
    unittest.main()
