#include <NGIN/ECS/TypeRegistry.hpp>

struct ThrowingDestructor
{
    ThrowingDestructor(ThrowingDestructor&&) noexcept = default;
    ~ThrowingDestructor() noexcept(false);
};

int main()
{
    (void)NGIN::ECS::DescribeComponent<ThrowingDestructor>();
}
