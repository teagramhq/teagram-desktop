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

# Every Linux configure of the app in a workflow sets the flag. A job on an
# Ubuntu runner that configures the app calls either the centos_env build.sh
# or configure.sh, possibly with backslash continuations: join those first.
logical_run_commands() {
  yq -r '.jobs[] | select((.["runs-on"] // "") | test("ubuntu")) | .steps[]? | select(.run != null) | .run' "$1" |
    awk '{
      if (sub(/\\$/, "")) {
        buffer = buffer $0 " "
        next
      }
      print buffer $0
      buffer = ""
    }
    END {
      if (buffer != "") print buffer
    }'
}

linux_configures=0
for workflow in "${repo_root}"/.github/workflows/*.yml; do
  while IFS= read -r command; do
    [[ "${command}" == *'configure.sh'* || "${command}" == *'centos_env/build.sh'* ]] || continue
    linux_configures=$((linux_configures + 1))
    [[ "${command}" == *"${flag}"* ]] ||
      fail "${workflow}: Linux configure does not set ${flag}: ${command}"
  done < <(logical_run_commands "${workflow}")
done
# canary.yml, linux.yml, linux-arm64.yml and unit_feedback.yml each configure.
[[ "${linux_configures}" -ge 4 ]] ||
  fail "Found ${linux_configures} Linux configure calls in workflows, expected at least 4."

# The snap part that builds the app configures it with cmake.
snap_file="${repo_root}/snap/snapcraft.yaml"
snap_flags="$(yq -r '.parts.telegram["cmake-parameters"][]' "${snap_file}" | grep -c -F -- "${flag}" || true)"
[[ "${snap_flags}" -eq 1 ]] ||
  fail "${snap_file}: the telegram part does not set ${flag} exactly once."

printf '%s\n' 'Linux text backend flag: ok.'
