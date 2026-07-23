#include <NGIN/ECS/TypeRegistry.hpp>

struct ThrowingRelocation
{
    ThrowingRelocation(const ThrowingRelocation&) noexcept(false);
    ThrowingRelocation(ThrowingRelocation&&) noexcept(false);
};

int main()
{
    (void)NGIN::ECS::DescribeComponent<ThrowingRelocation>();
}
