#!/bin/sh
# Runs sensor, voter and monitor together for five seconds.
# Usage: demo.sh <directory of the binaries> [--rt]
set -eu
bin=$1
shift
"$bin/rsv-sensor" --instance demo --fault-rate 0.1 --duration 7 --verbose "$@" &
"$bin/rsv-voter" --instance demo --cpu 0 --duration 5 "$@" &
"$bin/rsv-monitor" --instance demo --alarm-limit 5 --duration 6 &
wait
