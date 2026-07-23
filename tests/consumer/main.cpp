#include <NGIN/ECS/ECS.hpp>

struct Position
{
    int Value {0};
};

int main()
{
    NGIN::ECS::World world;
    (void)world.Spawn(Position {42});

    int value = 0;
    NGIN::ECS::Query<NGIN::ECS::Read<Position>> query {world};
    query.ForEach([&](auto row) {
        value = row.template Get<Position>().Value;
    });
    return value == 42 ? 0 : 1;
}
