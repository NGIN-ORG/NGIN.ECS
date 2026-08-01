# Changelog

## 0.4.0 - 2026-08-01

Performance, parallelism, and profiling release. The 0.3 simulation and
scheduling model remains the normal authoring path.

### Added

- Entity and archetype reservation, batch despawn, and reusable structural
  capacity for large population changes.
- Persistent worker pools and explicit per-system
  `IterationPolicy::ParallelChunks` with a serial small-work fallback.
- Configurable simulation worker counts and query run statistics.
- Disabled, bounded rolling, and trace diagnostics with owning frame profiles
  and capped Chrome Trace JSON export.
- Release benchmark metadata, noise reporting, dense workloads, parallel
  scaling cases, and diagnostics overhead cases.

### Changed

- Entity lookup caches storage locations and typed creation reuses signatures.
- Structural transitions cache destination archetypes, reuse empty chunks, and
  bulk-copy trivially copyable component storage.
- Dense query plans cache component-column bindings per matching archetype.
- Deferred commands use inline monotonic payload storage before falling back to
  the configured allocator.
- Standalone and NGIN package versions now target 0.4.x consumers.

### Compatibility

Existing 0.3 simulation ownership, schedule authoring, serial behavior, change
detection, command ordering, and deterministic execution remain supported.
Chunk-parallel execution and retained diagnostics are opt-in.

## 0.3.0 - 2026-08-01

Breaking simulation and scheduling redesign.

### Added

- `Simulation` ownership facade with strong named schedules, configurable
  pipeline, startup/fixed/variable clocks, resources, and events.
- `Schedule`, explicit `RunContext`, serial/parallel/deterministic-parallel
  executors, run conditions, system groups, and main-thread/exclusive lanes.
- Inferred `Schedule::Each`, optional component parameters, typed chunk spans,
  cached query plans, schema generations, batch spawn, and transition caches.
- Per-system local state and resource/event conflict metadata.
- Compiled-graph text, versioned JSON, and DOT diagnostics with constraint
  reasons, timing, command counts, and failure state.

### Changed

- Change detection uses explicit change-version terminology and boundaries.
- Low-level schedule execution never advances world time or versions.
- Dense queries avoid row scratch work and per-row component-column lookup.

### Removed

- The 0.2 `Scheduler`, implicit tick advancement, and compatibility aliases.

## 0.2.0 - 2026-07-23

First supported public release.

### Added

- Strong generational `EntityId` and `SystemId` values.
- Archetype/SoA storage with tags and row-level added/changed ticks.
- Typed `Read`, `Write`, `Optional`, `With`, `Without`, `Added`, and `Changed`
  query terms.
- Callback-scoped typed row and chunk views.
- Deferred structural commands and buffer-local `DeferredEntity` tokens.
- Deterministic serial scheduler with conflict stages, barriers, explicit
  ordering, cycle diagnostics, and automatic dirty-plan rebuild.
- Installed CMake package, source-tree consumer, NGIN package wrapper, examples,
  randomized tests, sanitizer matrix, and repeatable JSON-line benchmarks.

### Safety

- Transactional row construction and archetype migration.
- Allocation rollback for partial chunk construction.
- Correctly aligned command payload ownership without byte relocation.
- Completed-prefix command flush cleanup.
- Active-query structural mutation guards.
- Automatic changed marking on mutable access.
- Generation retirement and component metadata collision checks.

### Removed

- Unshipped skeleton helpers and source file.
- Prototype lowercase query aliases and optional-term spelling.
- Public raw archetype/debug mutation access.
- Deferred whole-world clear.
- Two-step prototype scheduler registration.
- Undeclared `NGIN.Core` and `NGIN.Reflection` package dependencies.

### Compatibility

Documented 0.2.x source usage follows semantic versioning. Detail headers and
binary ABI are not stable compatibility surfaces. Version 0.3.0 may make
source-breaking changes with migration notes.
