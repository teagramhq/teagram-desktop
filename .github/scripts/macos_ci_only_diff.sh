#!/usr/bin/env bash
set -euo pipefail

seen_path=false
while :; do
  path=''
  if IFS= read -r -d '' path; then
    seen_path=true
    case "$path" in
      .github/*) ;;
      *)
        printf 'false\n'
        exit 0
        ;;
    esac
  else
    # `git diff --name-only -z` always terminates paths with NUL. An
    # incomplete stream is not evidence that the checked inputs are unchanged.
    if [[ -n "$path" ]]; then
      printf 'false\n'
      exit 0
    fi
    break
  fi
done

if [[ "$seen_path" == true ]]; then
  printf 'true\n'
else
  printf 'false\n'
fi
