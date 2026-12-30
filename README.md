# Redundant sensor voter

Real-time majority voting on redundant aircraft sensors, in C++20 for Linux.

Three periodic tasks read groups of redundant sensors from shared memory, mask the faulty ones by
majority voting, and publish one trusted value per quantity. A separate process receives the alarms
and silences the quantities that raise too many.

```mermaid
flowchart LR
    S["<b>sensor</b><br/>simulated readings<br/>with injected faults"] -->|raw samples| R[("shared<br/>memory")]
    R --> V
    subgraph V["voter: one CPU, Rate Monotonic"]
        T["temperature<br/>3 sensors, 10 ms"]
        P["speed<br/>3 sensors, 20 ms"]
        A["altitude<br/>5 sensors, 40 ms"]
    end
    V -->|voted values| O[("shared<br/>memory")]
    V -->|alarms| Q[/"message queue"/]
    Q --> M["<b>monitor</b><br/>prints alarms"]
    M -->|silence a quantity| V
```

## Results

With real-time priorities no deadline was missed, even with four processes competing for the same CPU.

| Voter scheduling | Its CPU | Activations | Missed deadlines | Worst wake-up delay |
|---|---|--:|--:|--:|
| Default Linux scheduler | otherwise idle | 104,403 | 202 | 3.2 ms |
| Default Linux scheduler | 4 competing processes | 103,868 | 771 | 4.0 ms |
| `SCHED_FIFO`, Rate Monotonic | otherwise idle | 104,671 | 0 | 0.9 ms |
| `SCHED_FIFO`, Rate Monotonic | 4 competing processes | 104,678 | 0 | 0.9 ms |

All the 417,344 voted values were correct, although 47,217 samples contained at least one faulty
sensor.

Two runs of 30 seconds per row, base period of 1 ms (ten times faster than the default), on a laptop
with an Intel i7-11370H, Ubuntu with a standard kernel 7.0. The worst delay is close to the 1 ms period:
these are measurements, not guarantees, and a hard real-time system would need a `PREEMPT_RT` kernel.

## Try it

Docker provides the compiler and the tools; nothing else is needed.

```sh
docker build -t rsv-dev docker

# build and test
docker run --rm -u "$(id -u):$(id -g)" -v "$PWD":/work rsv-dev \
    sh -c 'cmake -S . -B build -G Ninja && cmake --build build && ctest --test-dir build'

# five-second demo with real-time priorities
docker run --rm --cap-add=SYS_NICE --ulimit rtprio=99 --ulimit memlock=-1 \
    -v "$PWD":/work rsv-dev scripts/demo.sh build --rt
```

An alarm looks like this (sensors 1 and 3 are broken, the other three agree):

```
monitor: altitude    alarm 4: sample 113, readings [10509 16234 10509 0 10509], voted 10509, faulty sensor 1,3
```

Without Docker: a C++20 compiler, CMake 3.22 or later, and `scripts/demo.sh build` (without `--rt` if
your user cannot set real-time priorities). Every program accepts `--help`.

To repeat the measurements (about two and a half minutes, needs at least four CPUs):

```sh
docker run --rm --cap-add=SYS_NICE --ulimit rtprio=99 --ulimit memlock=-1 \
    -v "$PWD":/work rsv-dev scripts/benchmark.sh build results/raw
```

## How it works

| Topic | Approach | Code |
|---|---|---|
| Voting | strict majority: 2f + 1 sensors mask f faults | [majority.hpp](include/rsv/majority.hpp) |
| Scheduling | `SCHED_FIFO`, Rate Monotonic priorities, absolute release times | [periodic_task.cpp](src/periodic_task.cpp), [rate_monotonic.cpp](src/rate_monotonic.cpp) |
| Sharing samples | double-buffered lock-free value, no priority inversion | [latched_value.hpp](include/rsv/latched_value.hpp) |
| Alarms | POSIX message queue, the real-time side never blocks | [voting_channel.hpp](include/rsv/voting_channel.hpp) |
| Aperiodic alarms | deadlines from a Total Bandwidth Server | [monitor.cpp](src/monitor.cpp) |

The reasons behind these choices, the fault assumptions and the known limits are in
[docs/DESIGN.md](docs/DESIGN.md).

## Tests

42 unit tests and one test that runs the three processes together. They include 600,000 random fault
patterns, concurrent access to the shared samples, and textbook examples for the scheduling formulas.
CI runs them in three builds: release, address + undefined behaviour sanitizers, thread sanitizer.

## Background

The starting point is a 2021 exercise of a university course on real-time systems, solved by Alessandro
Bianco and Diego Bruno as a kernel module in C for RTAI. In 2026 it was redesigned in C++20 for standard
Linux.
The original module is kept in [original/voter.c](original/voter.c) for reference: it does not build on its
own, because its header is lost. [docs/DESIGN.md](docs/DESIGN.md) compares the two versions.
