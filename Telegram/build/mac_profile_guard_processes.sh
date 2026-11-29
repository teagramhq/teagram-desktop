stop_and_reap_background_process() {
	local pid="${1:-}"
	if [[ -z "$pid" ]]; then
		return 0
	fi
	kill -TERM "$pid" 2>/dev/null || true
	wait "$pid" 2>/dev/null || true
}

stop_authenticated_cache_processes() {
	stop_and_reap_background_process "$AUTH_APP_PID"
	AUTH_APP_PID=""
	stop_and_reap_background_process "$AUTH_PROCESS_CAPTURE_PID"
	AUTH_PROCESS_CAPTURE_PID=""
	stop_and_reap_background_process "$AUTH_LOG_TAIL_PID"
	AUTH_LOG_TAIL_PID=""
	stop_and_reap_background_process "$AUTH_EVIDENCE_TAIL_PID"
	AUTH_EVIDENCE_TAIL_PID=""
}
