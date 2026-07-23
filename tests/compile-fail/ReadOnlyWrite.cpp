#include <NGIN/ECS/Query.hpp>

struct Position
{
    int Value;
};

int main()
{
    NGIN::ECS::World world;
    NGIN::ECS::Query<NGIN::ECS::Read<Position>> query {world};
    query.ForEach([](auto row) {
        row.template Get<Position>().Value = 1;
    });
}
