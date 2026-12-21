# NGIN.ECS Benchmarks

Choose a benchmark for the question you want to answer.

1. **Did NGIN.ECS get faster or slower on this machine?** Run the regression
   benchmark.
2. **What does a complete simulation step cost?** Run the frame benchmark.
3. **How does this workload compare with EnTT?** Run the opt-in comparison.

Do not compare numbers copied from different machines, compilers, build types,
or background-load conditions.

## Regression Benchmark

`ECSBenchmarks` tracks NGIN.ECS against checked-in same-machine baselines. It
covers individual and batch spawn, row and chunk queries, `Schedule::Each`,
deferred commands, archetype migration, despawn, and estimated storage.

```bash
cmake -S Dependencies/NGIN/NGIN.ECS \
  -B build/ngin-ecs-benchmarks \
  -DCMAKE_BUILD_TYPE=Release \
  -DNGIN_ECS_BUILD_BENCHMARKS=ON

cmake --build build/ngin-ecs-benchmarks --target ECSBenchmarks
./build/ngin-ecs-benchmarks/benchmarks/ECSBenchmarks
```

Each record reports minimum, median, p90, operation count, and a checksum. Use
the median for the normal comparison and p90 to spot noisy or unstable runs.

### Focused workloads

- `ngin.schedule.query.any` runs a scheduled query 10,000 times against 256
  matching archetypes. The first chunk has a match.
- `ngin.query.changed.sparse` counts one changed row in 100,000 rows 128 times.
- `ngin.schedule.parallel_chunks.fragmented` runs 64 updates across 1,024
  one-row archetypes on eight workers and verifies every final position.
- `ngin.spawn.batch` creates 100,000 entities with two data components and a
  tag. The measurement includes world construction and teardown.

## Frame and migration benchmark

Use the Release build configured above.

```bash
cmake --build build/ngin-ecs-benchmarks --target ECSFrameBenchmarks
./build/ngin-ecs-benchmarks/benchmarks/ECSFrameBenchmarks
```

`ECSFrameBenchmarks` reports median and p90 microseconds, estimated chunk
storage in bytes before warmup and after the final sample, and a checksum.
Each workload has one warmup and 15 measured samples. Validation runs after
each sample outside the timed region. The executable fails if a check fails.

- `spawn.reserved` and `spawn.reserved.batch` create 100,000 actors with two
  data components and one tag. The warmup populates reserved chunks and
  the free list. Samples include returning the IDs. Despawn, component checks
  and version checks run outside the timer. Compare with `ngin.spawn` and
  `ngin.spawn.batch`, which include world construction and teardown.
- `migration` adds velocity to 100,000 actors, then removes it from each.
  Each sample times all 200,000 transitions with both archetypes reserved.
  `migration.tracked` registers scheduled addition and change filters on
  position before timing. Both verify the original position for every ID.
- `frame.typical` times 12 calls to `Simulation::Step` per sample and reports
  time per step. Gravity and integration move awake actors. Deferred commands
  replace 128 sparks, set 1,000 health values and toggle sleep on 256 of
  100,000 actors each frame. Change filters update display positions and
  health bars and count newly spawned sparks. Timings include scheduling,
  synchronization and command playback. Display extraction runs on the CPU.
- `frame.churn` increases sleep transitions to 4,096 per frame.
  `frame.parallel` uses the typical workload with deterministic parallel
  execution and eight workers.

## EnTT Comparison

`ECSComparisonBenchmarks` runs matched NGIN.ECS and EnTT workloads in the same
process. Enabling it downloads only the benchmark dependency: EnTT 3.16.0 at
commit `b4e58bdd364ad72246c123a0c28538eab3252672`. EnTT is never added to the
library, package, or normal build graph.

```bash
cmake -S Dependencies/NGIN/NGIN.ECS \
  -B build/ngin-ecs-comparison \
  -DCMAKE_BUILD_TYPE=Release \
  -DNGIN_ECS_BUILD_COMPARISON_BENCHMARKS=ON

cmake --build build/ngin-ecs-comparison \
  --target ECSComparisonBenchmarks

./build/ngin-ecs-comparison/benchmarks/ECSComparisonBenchmarks
```

On Windows, run `ECSComparisonBenchmarks.exe`. The default populations are
1,024, 16,384, and 262,144 entities. For a quick local pass:

```bash
./build/ngin-ecs-comparison/benchmarks/ECSComparisonBenchmarks \
  --entities 10000 \
  --warmup 1 \
  --iterations 3
```

### What It Measures

| Area | Scenarios |
| --- | --- |
| entity lifecycle | two-component create and destroy, wide-archetype destroy |
| direct access | lookup two components from known entity handles |
| structural change | remove and re-add `Velocity` |
| ordinary iteration | fragmented movement, a seven-system mixed update |
| selective queries | rare conjunction, exclude a 95% sleeping majority |
| overlapping work | ten overlapping two- and three-feature updates |
| wide data | write three and read five of twelve components |

The mixed worlds and component values are deterministic. Selectivity scenarios
populate 64 signatures so matching work can be separated from per-entity work.
Setup, group creation, and destructive-state rebuilding are outside timed
regions.

For rare, excluded-majority, and wide queries, the output includes both normal
EnTT views and pre-created owning groups. A view is EnTT's flexible query path;
an owning group is a specialized fast path for one known layout. NGIN.ECS uses
its normal archetype query in both comparisons. The overlapping scenario has no
group variant because those groups would compete for ownership of the same
component pools.

### Fairness Contract

- Both libraries use the same compiler, build type, values, and populations.
- Stable scenarios reuse one populated state; destructive scenarios rebuild it.
- One warmup and the median of seven samples are used by default.
- Checksums must match or the executable fails.
- The final table reports median nanoseconds per logical operation.

The libraries do not use identical storage strategies. NGIN.ECS automatically
marks mutable access changed and migrates rows between archetypes; EnTT mutable
references do not perform the same tracking, and add/remove updates sparse
sets. The benchmark compares normal public operations, not isolated internals.

## 0.4.0 Reference Run

An indicative Windows 11, Clang 22.1.8, Release run on 2026-08-01 produced the
following ratios at 262,144 entities. Lower time wins.

| Scenario | NGIN.ECS ns/op | Versus EnTT view |
| --- | ---: | ---: |
| rare conjunction | 0.63 | 31.0× faster |
| excluding a 95% majority | 1.03 | 31.4× faster |
| overlapping queries | 0.77 | 3.64× faster |
| mixed seven-system update | 1.16 | 1.34× faster |
| fragmented movement | 1.20 | 1.17× faster |
| wide-component iteration | 6.69 | 1.14× faster |
| wide-archetype destruction | 84.95 | 1.34× faster |
| two-component lookup | 3.95 | 1.38× slower |
| two-component creation | 67.31 | 2.32× slower |
| add/remove transition | 33.49 | 5.10× slower |

This was a 15-sample Windows 11, Clang 22.1.8, `-O3` run at 262,144 entities.
The add/remove result improved by roughly 10× from the first 0.4 baseline after
transition caching and reusable empty chunks. Specialized EnTT owning-group
results stay visible in the raw output for workloads that can use them.

The native benchmark also exercises persistent chunk parallelism. On the same
machine, eight workers reduced the formal 262,144-row, 64-frame memory batch
from 22.5 ms to 4.44 ms (5.08×). The 100,000-row compute-heavy loop fell from
57.9 ms to 7.97 ms (7.26×). A 1,024-row workload selected the serial fallback
and stayed within the serial reference time.

Treat every figure here as a reference for reproducing the test—not a promise
for unrelated hardware.

## Linux Transition Optimization Run

On 2026-11-24, the add/remove optimization was measured on an Intel Core
i7-13700KF running Linux 6.18.58.1 under WSL2, with GCC 15.2.0 and Release
`-O3 -DNDEBUG`. Both builds used the same NGIN.Base Foundation
(`276f2548402d7eba445cfb686cc40798eb9440e9`) and the EnTT revision above.
The ECS baseline was `95b1c6e3f9052d7e4e58c9a41bc4241bd34eb491`.

Each process ran 262,144 entities with one warmup and 15 measured samples.
Runs were pinned to logical CPU 22 in baseline, optimized, optimized,
baseline order. The table reports the midpoint of the two process medians
for each build in nanoseconds per operation. All comparison checksums matched.

| Scenario | Baseline | Optimized | Change |
| --- | ---: | ---: | ---: |
| NGIN.ECS add/remove | 34.183 | 20.790 | −39.2% |
| EnTT add/remove | 5.721 | 5.647 | −1.3% |
| NGIN.ECS two-component lookup | 5.088 | 4.433 | −12.9% |
| NGIN.ECS fragmented movement | 1.016 | 0.986 | −3.0% |
| NGIN.ECS rare conjunction | 0.505 | 0.504 | −0.2% |
| NGIN.ECS excluding a 95% majority | 0.653 | 0.670 | +2.5% |
| NGIN.ECS overlapping queries | 0.849 | 0.842 | −0.8% |
| NGIN.ECS wide-component iteration | 8.222 | 8.381 | +1.9% |
| NGIN.ECS mixed seven-system update | 1.501 | 1.861 | +24.0% |

The gap to EnTT on add/remove narrowed from 5.98× to 3.68×. The transition
checksum was `1146166297654984704`, and the benchmark flagged none of the
four runs as noisy for that scenario. A CPU-time instruction-pointer profile
of the two-component transition loop attributed 322 of 771 baseline samples
to row migration and swap removal, and 220 to the two transition lookups.
After combining those lookups into one flat hash map lookup, 85 of 618 samples
were in the lookup path. The update also removed integer division from chunk
selection and skipped trivial destructor calls.

A separate 262,144-entity run kept a nontrivial move-only component while
alternately removing and adding a third component. That run used the same
warmup and sample counts and improved from 38.50 to 24.63 ns/op. It verified
every component value at the end, checked the number of live components
after each sample, and checked for leaks after destroying the world. The
final checksum matched at `68724195328`.
Focused tests also covered cached type collisions, clearing a populated
transition cache, and retrying after a component copy throws.

The benchmark flagged the two-component lookup and mixed update as noisy in
all four comparison processes. The mixed update was repeated on its own with
nine warmups and 81 measured samples per process. The benchmark still flagged
those runs as noisy, and the regression seen in the full run did not recur.
The isolated mixed workload measured 1.479 to 1.342 ns/op, a control checking
the migrated row layout measured 1.373 to 1.361 ns/op, and a control spawning
the same component sets directly measured 1.346 to 1.371 ns/op. Checksums
matched across the controls. The original population path produced equal
signatures, chunk occupancies, and row order across builds.

To repeat the matched comparison from the NGIN workspace root, select GCC
15.2.0 as `CXX` and adjust the CPU number for the host:

```bash
ecs=Dependencies/NGIN/NGIN.ECS
baseline_dir=build/ecs-comparison-source
mkdir -p "$baseline_dir/NGIN.ECS" build/ecs-comparison-results
ln -sfn "$(realpath Dependencies/NGIN/NGIN.Base)" "$baseline_dir/NGIN.Base"
git -C "$ecs" archive 95b1c6e3f9052d7e4e58c9a41bc4241bd34eb491 |
  tar -x -C "$baseline_dir/NGIN.ECS"

cmake -G Ninja -S "$baseline_dir/NGIN.ECS" -B build/ecs-comparison-baseline \
  -DCMAKE_BUILD_TYPE=Release -DNGIN_ECS_BUILD_COMPARISON_BENCHMARKS=ON
cmake -G Ninja -S "$ecs" -B build/ecs-comparison-optimized \
  -DCMAKE_BUILD_TYPE=Release -DNGIN_ECS_BUILD_COMPARISON_BENCHMARKS=ON
cmake --build build/ecs-comparison-baseline --target ECSComparisonBenchmarks
cmake --build build/ecs-comparison-optimized --target ECSComparisonBenchmarks

run=0
for variant in baseline optimized optimized baseline; do
  run=$((run + 1))
  taskset -c 22 "build/ecs-comparison-$variant/benchmarks/ECSComparisonBenchmarks" \
    --entities 262144 --warmup 1 --iterations 15 \
    > "build/ecs-comparison-results/$run-$variant.txt"
done
```

## Compact entity slots and typed spawn

On an Intel Core i7-13700KF under WSL2 (Linux 6.18.58.1), GCC 15.2.0
reported a reduction from 48 to 16 bytes for each `World::EntitySlot`.
At 262,144 occupied slots this saves 8 MiB of index data. This figure excludes
spare capacity and the allocator. `World::Stats()` measures chunk capacity
separately.

The baseline was NGIN.ECS `9f8c847921e05fa4df8d30a4063666f79d403e6e`.
Both builds used NGIN.Base `3f184f00d21764578b420a3f51caf4a1d103b87e`,
the pinned EnTT revision above and Release `-O3 -DNDEBUG`. The table shows
nanoseconds per logical operation at 262,144 entities. Lower is faster.

| Workload | Before | After | EnTT | EnTT owning group |
| --- | ---: | ---: | ---: | ---: |
| Create with two components | 51.854 | 28.476 | 14.597 | — |
| Destroy with two components | 13.278 | 8.637 | 15.990 | — |
| Read two components by handle | 4.037 | 2.813 | 2.504 | — |
| Add or remove Velocity | 18.831 | 12.188 | 4.897 | — |
| Fragmented movement | 0.894 | 0.860 | 2.211 | — |
| Seven-system update | 1.286 | 1.219 | 2.052 | — |
| Rare conjunction | 0.461 | 0.451 | 52.677 | 0.620 |
| Exclude a 95% majority | 0.604 | 0.595 | 27.417 | 2.502 |
| Overlapping queries | 0.782 | 0.777 | 5.418 | — |
| Wide iteration | 7.036 | 5.450 | 14.325 | 1.954 |
| Wide destruction | 43.731 | 37.265 | 90.138 | — |

The native 100,000-entity batch spawn workload fell from 6.273 to 2.369 ms
and the deferred command workload from 8.865 to 6.183 ms. These timings
include world construction and teardown. Native chunk writes rose from
56 to 57.5 microseconds and parallel compute from 13.016 to 13.296 ms.
The comparison harness flagged every mixed update run and all four baseline
lookup runs as noisy. Treat small differences cautiously.

To repeat, use the two build trees described above with the baseline revision
in this section. Enable both benchmark options in both builds. Run each suite
in order A B B A B A A B, with A as baseline and B as the modified build.
The comparison ran on logical CPU 22 with the default three populations.
The native suite used all 24 logical CPUs and its built-in single warmup.
Both suites took 15 samples per process.

```bash
taskset -c 22 "$build/benchmarks/ECSComparisonBenchmarks" --warmup 2 --iterations 15
taskset -c 0-23 "$build/benchmarks/ECSBenchmarks"
```

Each result is the median of four process medians. EnTT timings come from
the same processes as the modified ECS. All comparison checksums matched
across libraries and builds. Some checksums only count entities, so the
lifecycle and change detection tests also verify values and versions.

## Scheduled queries, change filtering and bulk spawn

The baseline was NGIN.ECS `f7b0e20`. Both builds used the same updated
`Benchmarks.cpp`, NGIN.Base `3f184f0`, GCC 15.2.0 and Release
`-O3 -DNDEBUG` on an i7-13700KF under WSL2. The runs used logical CPUs 0–23
in A B B A B A A B order, where A is the baseline. Each number is the median
of four process medians, with one warmup and 15 samples per process.

| Workload | Before (µs) | After (µs) |
| --- | ---: | ---: |
| Scheduled Any, 10,000 runs over 256 signatures | 18,157 | 370.5 |
| Sparse Changed, 128 counts of 100,000 rows | 3,818 | 67 |
| Parallel fragmented, 64 updates of 1,024 signatures | 9,802.5 | 7,613 |
| Batch spawn, 100,000 entities | 2,972 | 1,997 |
| Dense serial Each, 100,000 entities | 83 | 83.5 |
| Migration including spawn, 100,000 entities | 2,308 | 2,516 |

The scheduled Any workload isolates plan reuse. A system that spends most of
its time in callbacks will see a smaller relative benefit. The sparse,
fragmented, batch, dense and migration workloads had at least one noisy
process. Migration took about 9% longer in this run. Retained components
now carry their change summaries across moves.

## Migration, filter storage and frame results

The table shows microseconds on the same i7-13700KF under WSL2, with GCC
15.2.0, Release `-O3 -DNDEBUG`, NGIN.Base `3f184f0` and logical CPUs 0–23.
The three builds used the same workloads from `Benchmarks.cpp` and
`FrameBenchmarks.cpp`. A is the original ECS, B is the scheduled change
tracking checkpoint and C includes compact sequences, single-pass migration
and the filtered iteration changes. Each entry is the median of four process
medians in A B C C B A B C A A C B order. Lower is faster.

| Workload | A · f7b0e20 | B · d4853f7 | C · follow-up |
| --- | ---: | ---: | ---: |
| Spawn and add velocity, including teardown | 2,239 | 2,516.5 | 2,287.5 |
| 200,000 reserved transitions | 2,427.9 | 2,807.2 | 2,645.4 |
| Same transitions with two scheduled filters | 2,470.0 | 3,146.9 | 3,066.6 |
| Typical serial step | 445.9 | 550.6 | 505.5 |
| High-churn serial step | 592.7 | 709.0 | 656.4 |
| Typical eight-worker step | 552.9 | 575.8 | 576.3 |
| Individual spawn, including teardown | 3,922.5 | 2,631.5 | 3,058.0 |
| Batch spawn, including teardown | 2,730.0 | 1,745.5 | 1,990.5 |

All frame and migration checksums matched across builds. A lacks the
stage-level change tracking introduced in B. These scenarios produce the
same visible state on A, but that baseline cannot distinguish all same-tick
writes. C recovered most of the regression in the original migration test.
The reserved tests isolate the remaining cost of maintaining change metadata.
Serial steps improved over B, while the parallel step was essentially flat.

Standalone spawn times increased from B to C. Both spawn workloads flagged
eight of twelve processes as noisy. A separate spawn-only probe showed more
minor page faults with C. Disabling glibc heap trimming for the probe reversed
the batch slowdown and reduced the individual spawn gap. The table uses
the system allocator defaults.

For the two scheduled filters, subtracting untracked storage from tracked
storage gave 3,207,232 bytes in B and 800,800 bytes in C before the first
migration. After both reserved archetypes had held rows, the figures were
3,207,232 and 1,603,616 bytes. The typical frame's total estimated chunk
storage fell from 12,956,832 to 12,145,904 bytes. These figures measure
capacity reported by `World::Stats()` and exclude allocator and metadata costs.

## Spawn performance with uniform versions

The table compares the ECS before the spawn regression (A), the compact
tracking checkpoint (B) and the uniform version implementation (C). All three
ran the same benchmark sources with GCC 15.2.0, Release `-O3 -DNDEBUG`,
NGIN.Base `3f184f0` and logical CPUs 0–23 on the i7-13700KF under WSL2.
Each entry is the median of four process medians, in microseconds, in
A B C C B A B C A A C B order. Lower is faster.

| Workload | A · d4853f7 | B · 040e9cd | C · uniform versions |
| --- | ---: | ---: | ---: |
| Individual spawn including teardown | 2,572.5 | 2,897.5 | 2,586.0 |
| Batch spawn including teardown | 1,736.5 | 1,927.5 | 827.5 |
| Individual spawn into reserved chunks | 861.3 | 945.3 | 777.9 |
| Batch spawn into reserved chunks | 445.3 | 407.5 | 256.5 |
| Spawn and add velocity including teardown | 2,414.0 | 2,251.5 | 2,189.5 |
| 200,000 reserved transitions | 2,747.2 | 2,588.5 | 2,386.8 |
| Same transitions with two scheduled filters | 3,165.8 | 3,065.1 | 2,781.4 |
| Typical serial step | 547.6 | 503.4 | 484.5 |
| High-churn serial step | 714.3 | 645.5 | 633.1 |
| Typical eight-worker step | 569.1 | 562.4 | 571.6 |

All `ECSFrameBenchmarks` checksums matched across builds. The native harness
flagged ten of twelve individual spawn processes and eight of twelve batch
spawn processes as noisy. Use the reserved cases to assess reuse separately
from allocation and teardown. The parallel step varied by more than the
difference between B and C across runs.

A separate repeat of the native spawn measurements used 16 process medians
per build, repeating the same order four times. Individual spawn measured
2,584, 2,979 and 2,507.5 µs for A, B and C respectively. Batch spawn measured
1,657, 1,874.5 and 848 µs. Individual spawn recovered to roughly A's level.
The larger batch improvement held across both comparisons.

Uniform versions avoid filling the reserved tick arrays at spawn. The first
write can pay for initializing a changed column. A separate local probe timed
a 100,000-entity batch followed by a row query that added velocity to position.
The median first update rose from 126 to 160 µs, while spawn and update
together fell from 1,261 to 768 µs. The probe excluded teardown and used
four process medians per build with one warmup and 15 samples per process.

B and C both reported 12,145,904 bytes of estimated chunk storage for the
typical frame. Scheduled tracking still used 1,603,616 bytes after both
reserved migration archetypes had held rows. The estimate excludes metadata,
including the two new flags per component column.
