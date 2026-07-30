# NGIN.ECS Benchmarks

This directory contains two benchmark surfaces with different purposes.

## Regression Benchmark

`ECSBenchmarks` is the checked-in same-machine regression benchmark used by the
`0.2.x` release process. It measures:

- spawn;
- read and write queries;
- deferred spawn and command flush;
- component migration;
- despawn;
- estimated world storage.

Enable it with:

```bash
cmake -S Dependencies/NGIN/NGIN.ECS \
  -B build/ngin-ecs-benchmarks \
  -DCMAKE_BUILD_TYPE=Release \
  -DNGIN_ECS_BUILD_BENCHMARKS=ON

cmake --build build/ngin-ecs-benchmarks --target ECSBenchmarks
./build/ngin-ecs-benchmarks/benchmarks/ECSBenchmarks
```

## EnTT Comparison Benchmark

`ECSComparisonBenchmarks` runs matched NGIN.ECS and EnTT workloads in one
process. It is opt-in and does not add EnTT to the NGIN.ECS library, installed
package, or normal build graph.

The target pins EnTT `3.16.0` at commit
`b4e58bdd364ad72246c123a0c28538eab3252672`. CMake downloads that source only
when the comparison option is enabled.

The scenarios are inspired by
[`abeimler/ecs_benchmark`](https://github.com/abeimler/ecs_benchmark):

| Scenario | Timed work |
| --- | --- |
| `create.two_components` | Individually create entities with position and velocity |
| `destroy.two_components` | Destroy a pre-created set of two-component entities |
| `get.two_components` | Look up position and velocity from known entity handles |
| `add_remove.velocity` | Remove and re-add velocity for every entity |
| `iterate.fragmented_movement` | Update position through a two-component query over a mixed world |
| `update.mixed_seven_systems` | Run movement, data, complex, health, damage, sprite, and render passes |
| `query.rare_conjunction` | Read the 6.25% of entities matching four otherwise-common feature tags across 64 signatures |
| `query.excluded_majority` | Run 32 stable frames while updating the 5% of moving entities that do not have `Sleeping` |
| `frame.overlapping_queries` | Run ten overlapping two- and three-feature position-update systems across 64 signatures |
| `iterate.wide_components` | Update three and read five components from a twelve-component stable population |
| `destroy.wide_archetype` | Destroy pre-created entities containing twelve components |

The mixed world is deterministic:

- every entity has `Position`;
- four out of five have `Velocity`;
- two out of three have `Data`;
- three out of four have `Health`, `Damage`, and `Sprite`.

This produces several archetypes in NGIN.ECS and several overlapping sparse
sets in EnTT. The seven-system workload measures a small frame-shaped slice
instead of only a synthetic component loop.

The archetype-selectivity scenarios use 64 populated signatures. Four queried
feature tags are each present on roughly three quarters of the entities, while
only four signatures contain all four features. Six additional partition tags
make the signatures distinct without participating in the query. This tests
whether a library can reject non-matching populations before entering its
per-entity loop.

`query.excluded_majority` places `Position` and `Velocity` on every entity and
`Sleeping` on 95% of them. Each sample runs 32 stable frames so the measurement
is dominated by repeated query execution rather than timer resolution.

The comparison emits `EnTT.group` records for the rare-conjunction,
excluded-majority, and wide-component scenarios. These use pre-created owning
groups specialized for that exact query; group creation and initial
reordering are outside the timed region. The normal `EnTT` records use views.
Both are useful:

- a view represents EnTT's flexible, overlapping query path;
- an owning group represents its fastest specialized path for a known hot
  query;
- NGIN.ECS uses the same generic archetype query path in both comparisons.

The overlapping-query scenario intentionally has no owning-group variant.
Fully owning all of those combinations simultaneously would require
conflicting ownership of the same component pools and would not be an
equivalent general solution.

Configure and run:

```bash
cmake -S Dependencies/NGIN/NGIN.ECS \
  -B build/ngin-ecs-comparison \
  -DCMAKE_BUILD_TYPE=Release \
  -DNGIN_ECS_BUILD_COMPARISON_BENCHMARKS=ON

cmake --build build/ngin-ecs-comparison \
  --target ECSComparisonBenchmarks

./build/ngin-ecs-comparison/benchmarks/ECSComparisonBenchmarks
```

The default entity counts are `1,024`, `16,384`, and `262,144`. A shorter run
can select one count:

```bash
./build/ngin-ecs-comparison/benchmarks/ECSComparisonBenchmarks \
  --entities 10000 \
  --warmup 1 \
  --iterations 3
```

Use `ECSComparisonBenchmarks.exe` on Windows.

## Measurement Contract

- Both libraries are compiled by the same C++ compiler and CMake build type.
- Each scenario uses the same component values and entity distribution.
- Setup is outside the timed region.
- EnTT owning-group creation and initial pool reordering are setup.
- Destructive scenarios rebuild their state before every sample.
- Stable query and lookup scenarios reuse one populated state.
- One warmup and the median of seven samples are used by default.
- Minimum, median, p90, operation count, and a checksum are emitted as JSON.
- The final table reports median nanoseconds per logical operation.
- The executable fails when matched NGIN.ECS and EnTT checksums differ.

The comparison uses each library's normal mutable access. NGIN.ECS marks
written components changed; EnTT direct mutable references do not provide the
same automatic change-tracking semantic. Results therefore compare normal
user-facing operations, not identical internal work.

Adding or removing a component also represents different storage strategies:
NGIN.ECS migrates an entity between archetypes, while EnTT updates independent
sparse-set storage. The benchmark intentionally reports that user-visible
operation without presenting it as a storage-engine microbenchmark.

Results are meaningful only when collected on the same machine, compiler,
build flags, process conditions, and pinned revisions. They are not comparable
to tables copied from another machine.
