# NGIN.ECS Documentation

Start with [QuickStart](QuickStart.md), then use the focused documents as
contracts for each part of the 0.2.x API.

- [Installation](Installation.md)
- [Entities](Entities.md)
- [Component requirements](ComponentRequirements.md)
- [Storage](Storage.md)
- [Queries](Queries.md)
- [Commands](Commands.md)
- [Systems](Systems.md)
- [Change detection](ChangeDetection.md)
- [Errors, invalidation, and threading](ErrorsAndThreading.md)
- [API summary](API.md)
- [Prototype migration](Migration.md)

The supported umbrella include is:

```cpp
#include <NGIN/ECS/ECS.hpp>
```

Focused headers are also supported. Headers under `NGIN/ECS/Detail` are
implementation details and are excluded from the compatibility policy.
