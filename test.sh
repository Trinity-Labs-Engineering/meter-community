#!/usr/bin/env bash

set -euo pipefail

SCRIPT_DIR="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)"
SERVICE="${SERVICE:-${SCRIPT_DIR}/bin/houston_meter_service}"
PORT="${PORT:-7712}"

if [[ ! -x "${SERVICE}" ]]; then
    echo "Service not found: ${SERVICE}" >&2
    echo "Build it first with: ./build.sh" >&2
    exit 1
fi

if ! jack_lsp >/dev/null 2>&1; then
    echo "JACK is not running. Start JACK, then run this script again." >&2
    exit 1
fi

pids=()
monitor_pid=""
cleanup()
{
    trap - EXIT INT TERM
    for pid in "${pids[@]}"; do
        kill "${pid}" 2>/dev/null || true
    done
    if [[ -n "${monitor_pid}" ]]; then
        kill "${monitor_pid}" 2>/dev/null || true
    fi
    wait 2>/dev/null || true
}
trap cleanup EXIT INT TERM

"${SERVICE}" --port "${PORT}" --jack-name houston_meter_pre >"${TMPDIR:-/tmp}/houston_meter_pre.log" 2>&1 &
pids+=("$!")
"${SERVICE}" --port "$((PORT + 1))" --jack-name houston_meter_post >"${TMPDIR:-/tmp}/houston_meter_post.log" 2>&1 &
pids+=("$!")

sleep 1
"${SCRIPT_DIR}/meter_monitor.py" --pre-port "${PORT}" --post-port "$((PORT + 1))" &
monitor_pid="$!"
echo "Started JACK clients:"
echo "  houston_meter_pre  (HTTP http://127.0.0.1:${PORT})"
echo "  houston_meter_post (HTTP http://127.0.0.1:$((PORT + 1)))"
echo
echo "Connect in QjackCtl:"
echo "  source -> houston_meter_pre:post_in_l/post_in_r"
echo "  houston_meter_pre:post_out_l/post_out_r -> Guitarix input"
echo "  Guitarix output -> houston_meter_post:post_in_l/post_in_r"
echo "  houston_meter_post:post_out_l/post_out_r -> playback"
echo
echo "Press Ctrl-C to stop both instances."
wait "${monitor_pid}"
