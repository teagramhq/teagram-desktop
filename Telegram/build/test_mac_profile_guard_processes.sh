#!/usr/bin/env bash

set -euo pipefail

script_dir="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd -P)"
# shellcheck source=mac_profile_guard_processes.sh
source "$script_dir/mac_profile_guard_processes.sh"
test_tmp="$(mktemp -d)"
FIRST_PID=""
TEST_TMP_BASE="$test_tmp"
TEST_HOME="$test_tmp/home"
IPC_DIRECTORY="$test_tmp/ipc"
mkdir -p "$TEST_HOME" "$IPC_DIRECTORY"

AUTH_APP_PID=""
AUTH_PROCESS_CAPTURE_PID=""
AUTH_LOG_TAIL_PID=""
AUTH_EVIDENCE_TAIL_PID=""
WAITED_PIDS=()
wait() {
	WAITED_PIDS+=("$1")
	builtin wait "$@"
}

eval "$(sed -n '/^cleanup() {/,/^}/p' "$script_dir/test_mac_profile_guard.sh")"

sleep 60 &
AUTH_APP_PID=$!
sleep 60 &
AUTH_PROCESS_CAPTURE_PID=$!
sleep 60 &
AUTH_LOG_TAIL_PID=$!
sleep 60 &
AUTH_EVIDENCE_TAIL_PID=$!
child_pids=(
	"$AUTH_APP_PID"
	"$AUTH_PROCESS_CAPTURE_PID"
	"$AUTH_LOG_TAIL_PID"
	"$AUTH_EVIDENCE_TAIL_PID"
)
trap 'stop_authenticated_cache_processes; rm -rf "$test_tmp"' EXIT

cleanup

for pid in "${child_pids[@]}"; do
	if kill -0 "$pid" 2>/dev/null; then
		printf 'background child %s survived authenticated-cache cleanup\n' \
			"$pid" >&2
		exit 1
	fi
	waited=0
	for waited_pid in "${WAITED_PIDS[@]}"; do
		if [[ "$waited_pid" == "$pid" ]]; then
			waited=1
		fi
	done
	if (( waited == 0 )); then
		printf 'authenticated-cache cleanup did not wait for background child %s\n' \
			"$pid" >&2
		exit 1
	fi
done
if [[ -e "$TEST_HOME" || -e "$IPC_DIRECTORY" ]]; then
	printf 'profile guard cleanup did not remove successful fixture directories\n' >&2
	exit 1
fi
for variable in \
	AUTH_APP_PID \
	AUTH_PROCESS_CAPTURE_PID \
	AUTH_LOG_TAIL_PID \
	AUTH_EVIDENCE_TAIL_PID; do
	if [[ -n "${!variable}" ]]; then
		printf '%s was not cleared after reaping its child\n' "$variable" >&2
		exit 1
	fi
done
trap - EXIT
rm -rf "$test_tmp"
