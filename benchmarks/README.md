# NGIN.ECS Benchmarks

These benchmarks answer two different questions:

1. **Did NGIN.ECS get faster or slower on this machine?** Run the regression
   benchmark.
2. **How does this workload compare with EnTT?** Run the opt-in comparison.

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
