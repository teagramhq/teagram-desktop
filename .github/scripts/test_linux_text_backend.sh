#!/usr/bin/env bash
set -euo pipefail

repo_root="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/../.." && pwd)"
flag='DESKTOP_APP_USE_PANGO=OFF'
release_builder="${repo_root}/Telegram/build/docker/build.sh"
linux_build_doc="${repo_root}/docs/building-linux.md"

fail() {
  printf '%s\n' "$*" >&2
  exit 1
}

# The release Linux builder configures the app itself, so its configure line
# must carry the Qt text backend flag.
configure_line="$(grep -F './configure.sh' "${release_builder}" || true)"
[[ -n "${configure_line}" ]] || fail "No configure.sh call found in ${release_builder}."
[[ "${configure_line}" == *"${flag}"* ]] ||
  fail "configure.sh call in ${release_builder} does not set ${flag}."

# Every Linux build command in the Linux build doc must set the flag too.
commands="$(grep -c 'centos_env/build.sh' "${linux_build_doc}" || true)"
flags="$(grep -c -F -- "-D ${flag}" "${linux_build_doc}" || true)"
[[ "${commands}" -gt 0 ]] || fail "No centos_env/build.sh command found in ${linux_build_doc}."
[[ "${flags}" -eq "${commands}" ]] ||
  fail "${linux_build_doc}: ${commands} build commands but ${flags} set -D ${flag}."

printf '%s\n' 'Linux text backend flag: ok.'
