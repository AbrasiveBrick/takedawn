#!/usr/bin/env bash
# ns_run.sh <name> [S1_ENV switches..]: guarded_run.sh inside a network
# namespace of its own (rootless: unshare -rn), so a second test pair can run
# beside another: its own 127.0.0.1, so the same lobby port and the title's
# race ports, no packet from the other pair. The 127.0.0.1-only rule holds
# as it is (guarded_run.sh's abort on any other lobby address stays).
# Everything else (run folder, saves, logs, videos) is per run name already.
HERE="$(cd "$(dirname "$0")" && pwd)"
exec unshare -rn bash -c 'ip link set lo up || exit 3; exec "$@"' ns_run "$HERE/guarded_run.sh" "$@"
