#include <NGIN/ECS/World.hpp>
#include <NGIN/ECS/Query.hpp>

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

    for (int i = 0; i < 5; ++i)
    {
        (void)world.Spawn(Tag{});
    }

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

    return 0;
}
