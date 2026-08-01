#include <NGIN/ECS/Schedule.hpp>

int main()
{
    NGIN::ECS::Schedule schedule;
    (void)schedule.Each("Generic", [](auto&) {});
}
