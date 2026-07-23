# API Summary

Include all normal APIs with:

```cpp
#include <NGIN/ECS/ECS.hpp>
```

## World

```cpp
EntityId Spawn();
EntityId Spawn(Cs&&...);
void Despawn(EntityId);
bool IsAlive(EntityId) const;
UInt64 AliveCount() const;
void Clear();

bool Has<T>(EntityId) const;
const T* TryGet<T>(EntityId) const;
const T& Get<T>(EntityId) const;
T* TryGetMutable<T>(EntityId);
T& GetMutable<T>(EntityId);

void Add<T>(EntityId, T);
bool Remove<T>(EntityId);
void Set<T>(EntityId, T);
void MarkChanged<T>(EntityId);

UInt64 CurrentTick() const;
UInt64 PreviousTick() const;
void AdvanceTick();
WorldStats Stats() const;
```

## Query

Terms are `Read<T>`, `Write<T>`, `Optional<T>`, `With<T>`, `Without<T>`,
`Added<T>`, and `Changed<T>`.

```cpp
Query<Terms...> query {world};
Query<Terms...> query {world, sinceTick};

query.ForEach(callback);
query.ForEachChunk(callback);
```

Rows expose `Entity`, constrained `Get<T>`, constrained `TryGet<T>`, and
explicit `MarkChanged<T>` for declared writes. Chunk views expose `Count`,
`Row`, `EntityAt`, `Has`, and the same constrained component access by index.

## Commands

```cpp
DeferredEntity Spawn(Cs&&...);
void Despawn(EntityId or DeferredEntity);
void Add<T>(target, T);
void Remove<T>(target);
void Set<T>(target, T);
void Flush(World&);
void Clear();
UIntSize Size() const;
```

## Scheduler

```cpp
SystemId AddSystem(name, callable);
SystemId AddExclusiveSystem(name, callable);
void Before(SystemId first, SystemId second);
void After(SystemId first, SystemId second);
void Build();
void Run(World&);
```

Read-only diagnostics expose plan state, systems, stages, access sets, barrier
flags, last-run ticks, and explicit ordering edges.

## Detail Boundary

`Archetype`, `Chunk`, operation tables, metadata test policies, and storage
allocation hooks are implementation details. Public code must not depend on
headers under `NGIN/ECS/Detail`.
