#!/bin/sh
# Runs the three processes together for a few seconds and checks the outcome.
# Usage: end_to_end.sh <directory of the binaries>
set -eu
bin=$1
instance="e2e-$$"
out=$(mktemp -d)
trap 'kill $(jobs -p) 2>/dev/null || true; rm -rf "$out"' EXIT

"$bin/rsv-sensor" --instance "$instance" --fault-rate 0.3 --duration 4 >"$out/sensor" 2>&1 &
sensor=$!
"$bin/rsv-voter" --instance "$instance" --cpu -1 --duration 2 >"$out/voter" 2>&1 &
voter=$!
"$bin/rsv-monitor" --instance "$instance" --alarm-limit 5 --duration 3 >"$out/monitor" 2>&1 &
monitor=$!

status=0
wait "$voter" || status=1      # the voter fails by itself if a voted value is wrong
wait "$monitor" || status=1
wait "$sensor" || status=1
for quantity in altitude speed temperature; do
    grep -q "$quantity silenced after 5 alarms" "$out/monitor" || {
        echo "end_to_end: $quantity was never silenced"
        status=1
    }
done
if [ "$status" -ne 0 ]; then
    cat "$out/sensor" "$out/voter" "$out/monitor"
    exit 1
fi
echo "end_to_end: passed"
