#!/usr/bin/env bash
# Launch the extracted app as a user would and wait for its visible X11 startup.
set -euo pipefail

"$1" >"$2" 2>&1 &
pid=$!
trap 'kill "$pid" 2>/dev/null || true' EXIT

for ((attempt = 0; attempt < 120; attempt++)); do
    if ! kill -0 "$pid" 2>/dev/null; then
        break
    fi
    if grep -Fq '[x11] EGL output surface color space=' "$2" &&
       grep -Fq 'Application module initialized' "$2"; then
        exit 0
    fi
    sleep 0.25
done

cat "$2" >&2
exit 1
