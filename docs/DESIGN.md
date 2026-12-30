# Design notes

## From the 2021 exercise to this project

The starting point is a 2021 university exercise for a real-time systems course: a Linux kernel
module for RTAI, written in C, with three periodic tasks that vote on redundant aircraft sensors.
The rest of the original system (sensor simulator, monitor, build files) is lost. Its architecture is
known from a hand-drawn diagram, and this repository is a new implementation of that architecture in
C++20 on standard Linux. No code was carried over.

| 2021 exercise | This project | Reason |
|---|---|---|
| RTAI kernel module | User-space process with `SCHED_FIFO` | Runs on any Linux; a bug cannot crash the kernel |
| `rt_spv_RMS()` | Priorities computed from the periods | The same Rate Monotonic rule, now explicit and tested |
| `rt_task_wait_period()` | `clock_nanosleep()` with absolute times | Delays do not accumulate from one period to the next |
| `rtai_kmalloc()` shared memory | POSIX shared memory with `LatchedValue` | Readers can never see a half-written sample |
| RTAI mailbox | POSIX message queue, non-blocking send | The real-time side can never be blocked by the monitor |
| One `stop_req` area | One flag per quantity | A noisy sensor group does not hide the alarms of the others |
| Accept the first matching pair | Strict majority | See below |

Periods keep the original 1:2:4 ratio (temperature, speed, altitude). The original base period was
defined in a lost header, so the 10 ms default is a choice of this project.

### The bug in the original vote

```c
for (i = 0; i < TEMP_SIZE - 1; i++)
    for (j = 0; j < TEMP_SIZE; j++)          /* starts from 0, so j == i is possible */
        if (RSD->temperatures[i] == RSD->temperatures[j]) { /* accept */ }
```

With `i = 0` and `j = 0` sensor 0 is compared with itself, always matches, and is always accepted.
The redundancy had no effect whenever sensor 0 was the faulty one. Starting from `j = i + 1` fixes
that, but still accepts any two equal readings: out of `{0, 0, 1000, 1000, 1000}` it would choose 0.
`majority_vote()` requires more than half of the sensors to agree, and reports the absence of a
majority instead of guessing. `tests/majority_test.cpp` covers both cases.

## Fault assumptions

| Quantity | Sensors | Tolerated faults |
|---|--:|---|
| Temperature | 3 | one sensor reads 0 |
| Speed | 3 | one sensor reads a random value |
| Altitude | 5 | one sensor reads 0 and another one reads a random value |

With 2f + 1 sensors a strict majority masks f arbitrary faults. If more sensors fail and still agree
with each other, no vote can notice: `SelfCheckNoticesFaultsBeyondTheAssumptions` documents that limit.

## Real-time side

**Scheduling.** The three tasks share one CPU, as the assignment required. The shorter the period, the
higher the priority. All tasks have the same first release (the critical instant, the worst case for
fixed priorities). The periods are harmonic, so Rate Monotonic is feasible up to 100 % utilisation
instead of the 78 % given by the Liu & Layland bound for three tasks. At exit the voter prints the
utilisation and the worst-case response times computed from the longest *observed* executions. This is
an estimate: a guarantee would need a proven worst-case execution time.

**No blocking.** A voter activation does not allocate, lock a mutex or write to a file. It reads and
writes shared memory, and at most sends one message with a non-blocking call. If the mailbox is full
the alarm is dropped and counted.

**Shared samples without priority inversion.** With a mutex, a high-priority voter could wait for the
low-priority sensor process. With a plain seqlock, a voter that preempts the sensor in the middle of a
write could retry forever on the same CPU. `LatchedValue` keeps two copies and tells readers which one
is stable, so a reader that interrupts the writer succeeds at the first attempt.

**Overruns.** The deadline of an activation is the next release. A late activation is counted, and the
releases that already passed are skipped: with sensor data only the latest sample matters, and a burst
of late activations would delay the other tasks too.

## Monitor

Alarms arrive at unpredictable times, so the original design served them with a Total Bandwidth Server.
The dispatcher thread gives alarm *k* the deadline `d_k = max(r_k, d_(k-1)) + C_k / U_s` and wakes the
thread of the matching quantity. After a configurable number of alarms, that thread silences its own
quantity. The voter keeps masking the faults of a silenced quantity and only stops reporting them.

In theory TBS deadlines drive an EDF scheduler. Here the monitor runs with the default Linux scheduler
and the deadlines are only used to measure how promptly alarms are handled.

## Known limits

- The kernel used for the measurements is not `PREEMPT_RT`: latencies are measured, not guaranteed.
- Readings are compared for exact equality, as in the assignment. Real sensors need a tolerance.
- The sensors are simulated and the voted values are not consumed by a control loop.
- If the sensor process restarts, the voter must be restarted too, because it keeps the old mapping.
  Until then it counts every activation as stale.
