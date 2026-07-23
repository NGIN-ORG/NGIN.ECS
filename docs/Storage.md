# Storage Model

`NGIN.ECS` groups entities by component signature. Each signature owns one or
more fixed-capacity chunks, and each non-tag component has a separate
structure-of-arrays column.

For an archetype containing `Position`, `Velocity`, and `Player`, storage is
conceptually:

```text
entities:          E0 E1 E2 ...
Position:          P0 P1 P2 ...
Velocity:          V0 V1 V2 ...
Player data:       <none; empty tag>
added ticks:       one column per component
changed ticks:     one column per component
```

The default target is 64 KiB of row/component/tick capacity per chunk.
An oversized row receives capacity one. Empty tags allocate only tick columns.
Chunk size and allocator customization are not public 0.2.x features.

## Transitions

Spawn constructs a complete destination row before publishing its entity
location. Add/remove migration constructs the complete destination before
removing the source. Existing ticks are copied to the destination; a newly
added component receives the current added tick.

Despawn and source removal use swap removal. If the last row moves into the
removed slot, every component and tick column moves together and the entity
location is updated. Empty chunks are removed, and moving a chunk updates all
affected locations.

Supported relocation is non-throwing. Potentially throwing source moves are
avoided when a copy is available, and unsupported component contracts are
compile-time errors. Destination construction failures roll back completed
columns and leave the source row valid.

## Invalidation

Spawn, despawn, add, remove, and clear can invalidate all stored component
pointers, references, and views. `Set` and in-place writes do not structurally
relocate the row.

Storage classes under `NGIN/ECS/Detail` are implementation details. They may be
installed because public templates depend on them, but users must not construct
or mutate chunks/archetypes directly.
