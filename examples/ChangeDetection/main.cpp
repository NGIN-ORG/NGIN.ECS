#include <NGIN/ECS/World.hpp>
#include <NGIN/ECS/Query.hpp>
#include <NGIN/ECS/Schedule.hpp>

#include <iostream>

namespace Demo
{
    struct Tag {};
    struct Transform { float x, y, z; };
}

int main()
{
    using namespace NGIN::ECS;
    using namespace Demo;

    World world;

    (void)world.SpawnBatch(5, Tag {});

    Query<Added<Tag>> addedThisFrame {world};
    std::cout << "Added<Tag> this frame: " << addedThisFrame.Count() << "\n";

    world.AdvanceChangeVersion();
    const auto entity = world.Spawn(Transform{1.0f, 0.0f, 0.0f});
    auto& transform = world.GetMutable<Transform>(entity);
    transform.x += 2.0f;

    Query<Changed<Transform>> changedThisFrame {world};
    std::cout << "Changed<Transform> this frame: " << changedThisFrame.Count() << "\n";

    world.AdvanceChangeVersion();
    Query<Changed<Transform>> changedNextFrame {world};
    std::cout << "Changed<Transform> next frame: " << changedNextFrame.Count() << "\n";

    // A scheduled observer keeps its own baseline within a frame.
    Schedule schedule;
    SerialExecutor executor;
    NGIN::UIntSize changes = 0;
    (void)schedule.System("Observe", [&](Query<Changed<Transform>>& query) {
        changes = query.Count();
    });
    const RunContext context {.ChangeVersion = world.CurrentChangeVersion()};
    (void)schedule.Run(world, executor, context);
    world.Set(entity, Transform {4.0f, 0.0f, 0.0f});
    (void)schedule.Run(world, executor, context);
    std::cout << "Changes since the observer last ran: " << changes << "\n";

    return changes == 1 ? 0 : 1;
}
