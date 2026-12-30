#!/bin/sh
# Measures the voter with the default scheduler and with SCHED_FIFO, idle and with CPU hogs on the
# same CPU, then prints a Markdown table. Needs CAP_SYS_NICE and stress-ng: see README.md.
# Usage: benchmark.sh <directory of the binaries> <output directory>
# Optional environment: SECONDS_EACH (30), TICK_US (1000), VOTER_CPU (3), SENSOR_CPU (2).
set -eu
bin=$1
out=$2
seconds=${SECONDS_EACH:-30}
tick=${TICK_US:-1000}
voter_cpu=${VOTER_CPU:-3}
sensor_cpu=${SENSOR_CPU:-2}
mkdir -p "$out"

# The sensor process is identical in every scenario, so only the voter's scheduling changes.
"$bin/rsv-sensor" --instance bench --rt --cpu "$sensor_cpu" --period-us $((tick / 2)) \
    --fault-rate 0.1 >"$out/sensor.txt" &
sensor=$!
trap 'kill "$sensor" 2>/dev/null || true' EXIT

run() { # name, load (0/1), voter options
    name=$1
    load=$2
    shift 2
    if [ "$load" -eq 1 ]; then
        stress-ng --cpu 4 --taskset "$voter_cpu" --timeout $((seconds + 3)) --quiet &
        hogs=$!
        sleep 1
    fi
    "$bin/rsv-voter" --instance bench --tick-us "$tick" --cpu "$voter_cpu" --duration "$seconds" \
        --csv "$out/$name.csv" "$@" >"$out/$name.txt"
    if [ "$load" -eq 1 ]; then wait "$hogs" || true; fi
}

run default-idle 0
run fifo-idle 0 --rt
run default-load 1
run fifo-load 1 --rt

echo "| Voter scheduling | CPU load | Task | Activations | Missed deadlines | Skipped releases | Release jitter p99 / max (us) | Wrong values |"
echo "|---|---|---|--:|--:|--:|--:|--:|"
for scenario in default-idle fifo-idle default-load fifo-load; do
    case $scenario in
        default-*) policy="Default" ;;
        *) policy="SCHED_FIFO + RM" ;;
    esac
    case $scenario in
        *-idle) state="idle" ;;
        *) state="4 CPU hogs" ;;
    esac
    awk -F, -v p="$policy" -v l="$state" 'NR > 1 {
        printf "| %s | %s | %s | %d | %d | %d | %.0f / %.0f | %d |\n", p, l, $1, $4, $5, $6, $8, $9, $16
    }' "$out/$scenario.csv"
done
