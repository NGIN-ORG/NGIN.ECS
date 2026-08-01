#include <NGIN/ECS/Simulation.hpp>

#include <cstddef>
#include <iostream>

namespace Demo
{
    struct Transform { float x, y, z; };
    struct Velocity  { float vx, vy, vz; };
    struct PlayerTag {};
}

int main()
{
    using namespace NGIN::ECS;
    using namespace Demo;

    Simulation simulation {
        SimulationConfig {.FixedDeltaTime = 0.0}};

    for (int i = 0; i < 256; ++i)
    {
        (void)simulation.Spawn(Transform{float(i), 0.0f, 0.0f}, Velocity{1.0f, 2.0f, 3.0f}, PlayerTag{});
    }

    auto& update = simulation.Schedule(Update);
    (void)update.Each("Move", [](Transform& transform, const Velocity& velocity) {
      transform.x += velocity.vx;
      transform.y += velocity.vy;
      transform.z += velocity.vz;
    });

    (void)update.System("Spawner", [](Commands& commands) {
      for (int i = 0; i < 10; ++i)
      {
          (void)commands.Spawn(PlayerTag{});
      }
    });

    (void)update.System("Counter", [](Query<Read<PlayerTag>>& query) {
      NGIN::UIntSize total = 0;
      query.ForEach([&](auto) { ++total; });
      std::cout << "PlayerTag count: " << static_cast<std::size_t>(total) << "\n";
    });

    (void)simulation.Step(FrameInfo {.DeltaTime = 1.0 / 60.0});

    return 0;
}
