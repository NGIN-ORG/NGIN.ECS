#include <NGIN/ECS/Commands.hpp>
#include <NGIN/ECS/Entity.hpp>
#include <NGIN/ECS/Query.hpp>
#include <NGIN/ECS/Scheduler.hpp>
#include <NGIN/ECS/TypeRegistry.hpp>
#include <NGIN/ECS/World.hpp>

struct Position
{
    int Value;
};

int main()
{
    NGIN::ECS::World world;
    const auto entity = world.Spawn(Position {1});
    NGIN::ECS::Query<NGIN::ECS::Read<Position>> query {world};
    int value = 0;
    query.ForEach([&](auto row) {
        value = row.template Get<Position>().Value;
    });
    return world.IsAlive(entity) && value == 1 ? 0 : 1;
}
