# Component Requirements

A component is a normal, unqualified C++ object type. No base class,
registration macro, or default constructor is required.

At compile time, `NGIN.ECS` requires:

- an object type;
- a `noexcept` destructor;
- move construction or copy construction;
- safe relocation through the NGIN bitwise-relocation trait, a `noexcept`
  move constructor, or a `noexcept` copy constructor.

When a move may throw and copying is available, storage transitions prefer the
copy. A move-only component therefore needs a `noexcept` move constructor.
Unsupported transition types fail where their metadata is instantiated.

```cpp
struct MoveOnly
{
    MoveOnly(MoveOnly&&) noexcept = default;
    MoveOnly(const MoveOnly&) = delete;
    ~MoveOnly() noexcept = default;
};
```

Empty classes are tags. Tags have presence and change ticks but consume no
component column storage. Use `With<Tag>`, `Without<Tag>`, `Read<Tag>`, or
change filters; tags do not support `Write<Tag>` or mutable world access.

Component cv/ref qualifiers are normalized for type identity. Query terms
require the unqualified spelling to keep diagnostics and access declarations
clear. Duplicate spawn components and contradictory query terms are compile
errors.

Component IDs are process-local implementation keys derived from diagnostic
type names. They are collision checked inside each world, but they are not
serialization, network, save-game, or cross-build identifiers.

Specializing a bitwise-relocation trait is an advanced promise that raw
relocation establishes a valid destination and abandons the source without a
second destruction. An incorrect specialization causes undefined behavior.
