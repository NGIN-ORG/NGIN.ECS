# How Storage Works

You can use NGIN.ECS without knowing its storage internals. Read this page when
you are tuning data layout, investigating invalidation, or choosing component
boundaries.

## Archetypes And Chunks

Entities with the same set of component types share an archetype. Each
archetype stores rows in fixed-capacity chunks, with one contiguous column per
non-tag component.

For entities containing `Position`, `Velocity`, and the empty `Player` tag:

```text
entity IDs       E0 E1 E2 ...
Position         P0 P1 P2 ...
Velocity         V0 V1 V2 ...
Player           no data column
added versions   one column per component
changed versions one column per component
```

This structure-of-arrays layout lets a movement query stream through the two
columns it needs without loading unrelated component data.

Chunks target 64 KiB of entity, component, and version capacity. A row too
large for that target gets a one-row chunk. Each chunk reserves one block
for its added and changed versions. New rows with identical versions share
one value in the column summary. Spawning 1,000 entities together can
therefore avoid writing 1,000 identical timestamps.

A different version arriving through spawn or migration expands just the
affected version column into the reserved space. A writable query prepares
the changed versions once per chunk before the callback. Only mutable
access or an explicit mark changes a row's version. The first write can
therefore cost more than subsequent writes. When an empty chunk is reused,
the first row establishes fresh summaries.

Scheduled change filters can allocate extra storage beyond this target.
Each distinct scheduled `Added<T>` or `Changed<T>` filter uses four bytes
per row of capacity in a chunk containing `T`. Systems share
that storage. Empty reservations defer this allocation until first use.
A chunk that empties retains its arrays for reuse.

The stage sequence stays 64-bit. Before it exceeds 32 bits, the world adds
a second four-byte array to each tracked column and filter. This one-time
allocation preserves old stamps and subsequent writes across the carry.
New chunks in that world also use eight bytes per tracked row and filter.
`World::Stats().EstimatedStorageBytes` includes both arrays and excludes
allocator overhead and column metadata.

## Structural Changes

Each entity slot stores a generation, a row number and a chunk pointer. The
chunk owns its index and points to its archetype. Moving a chunk within the
archetype only changes that index. The chunk's storage stays in place.

Spawn maps each argument to its sorted column once per component pack.
Each world caches the last resolved layout and each archetype caches its last
add or remove transition. Clearing the world discards those references.

For trivially copyable components, `SpawnBatch` fills one chunk at a time.
It reuses freed entity indices first, then allocates fresh indices and fills
each component and version column over the new range. Other batches construct
individual rows so a throwing copy can be rolled back safely.

Adding or removing one component changes a single position in the sorted
signature. NGIN.ECS first reserves a row and constructs any new component.
It visits each retained column once to relocate the value and its versions
and fill the vacated row from the last row. It destroys any removed value,
fills that column's hole and updates both entity locations. Relocation cannot
throw.

Existing change versions travel with their components. A newly added component
gets the current added version.

Removal uses swap removal: the last row may move into the hole. Entity
locations and all component/version columns move together. Excess empty chunks
are removed, while each used archetype retains one empty chunk for fast reuse.

Reserve predictable capacity before a loading spike:

```cpp
world.ReserveEntities(250'000);
world.ReserveArchetype<Position, Velocity>(250'000);
```

Reserved chunks stay allocated after despawn so the next population can reuse
them. `World::Clear` releases all archetypes and reservations.

If construction of the new component throws, the destination row is
discarded before any retained values move. The [component requirements](ComponentRequirements.md)
make relocation itself non-throwing.

## What Invalidates References?

Assume that spawn, batch spawn, despawn, add, remove, and clear can invalidate
all component pointers, references, rows, chunks, and spans.

In-place writes and `Set` do not change the row's structure, but query-derived
references are still callback-scoped and must not escape iteration.

## Query Plans

Queries cache matching archetypes and component-column positions. Creating a
new archetype or calling `World::Clear` advances the world's schema generation;
cached plans notice and refresh automatically. Both `Each` and explicit
`System` query parameters retain their plans between runs. Rebinding a
schedule to another world refreshes the plans and starts fresh change baselines.

Each column summarizes its latest additions and writes. Queries skip chunks
that cannot pass a change filter, then test individual rows in the remaining
chunks. If every row passes, iteration skips building a row index. Filtered
queries still use row access even when the entire chunk matches.
Removing a recent row can leave a conservative summary until the next
write. Parallel iteration rebuilds a list of eligible chunks in reusable storage
on every run because occupancy can change without a new archetype.

Dense queries iterate physical rows directly. Typed chunk spans expose the
contiguous columns for high-throughput loops. See [Queries](Queries.md).

Types under `NGIN/ECS/Detail` implement this model. They may be installed
because public templates depend on them, but they are not public extension
points.
