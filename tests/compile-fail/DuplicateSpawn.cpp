#include <NGIN/ECS/World.hpp>

struct Position
{
    int Value;
};

int main()
{
    NGIN::ECS::World world;
    (void)world.Spawn(Position {1}, Position {2});
}
