#include <NGIN/ECS/World.hpp>
#include <NGIN/ECS/Query.hpp>
#include <NGIN/ECS/Scheduler.hpp>
#include <NGIN/ECS/Commands.hpp>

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

    World world;

    for (int i = 0; i < 256; ++i)
    {
        (void)world.Spawn(Transform{float(i), 0.0f, 0.0f}, Velocity{1.0f, 2.0f, 3.0f}, PlayerTag{});
    }

    Query<Write<Transform>, Read<Velocity>> moveQuery {world};
    moveQuery.ForEach([&](auto row) {
      auto&       transform = row.template Get<Transform>();
      const auto& velocity  = row.template Get<Velocity>();
      transform.x += velocity.vx;
      transform.y += velocity.vy;
      transform.z += velocity.vz;
    });

    Scheduler scheduler;
    (void)scheduler.AddSystem("Spawner", [](Commands& commands) {
      for (int i = 0; i < 10; ++i)
      {
          (void)commands.Spawn(PlayerTag{});
      }
    });

    (void)scheduler.AddSystem("Counter", [](Query<Read<PlayerTag>>& query) {
      NGIN::UIntSize total = 0;
      query.ForEach([&](auto) { ++total; });
      std::cout << "PlayerTag count: " << static_cast<std::size_t>(total) << "\n";
    });

    scheduler.Run(world);

    return 0;
}
