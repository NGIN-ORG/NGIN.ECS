#include <NGIN/ECS/Query.hpp>

struct Position
{
    int Value;
};

using InvalidQuery = NGIN::ECS::Query<
    NGIN::ECS::Read<Position>,
    NGIN::ECS::Write<Position>>;

static_assert(sizeof(InvalidQuery) != 0);
